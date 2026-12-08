require_relative 'yaml_ast'
require_relative 'gen_probe_base'

# The whole of a backend's babeltrace-library generator: require the FFI
# bindings, then emit one pretty-printer per event in the model.
#
# `render` is handed an event and one of its fields, and returns the statement
# that prints the field when the backend knows more about it than its type
# says (opencl decodes what a clGet*Info call returned), nil otherwise.
def print_babeltrace_lib(naming, render: ->(_event, _field) {})
  puts "require_relative '#{naming.backend}_library.rb'"
  add_babeltrace_event_callbacks(naming, "btx_#{naming.backend}_model.yaml", render: render)
end

# One `$event_lambdas` entry per event: a lambda that renders the event's
# payload as a string.
def add_babeltrace_event_callbacks(naming, file, render: ->(_event, _field) {})
  yaml_load_file_cached(file)[:stream_classes].each do |s|
    s[:event_classes].each do |e|
      # Handle payload_field_class not present, in this case empty array
      members = e[:payload_field_class]&.[](:members).to_a
      fields = members.reject { |f| length_field_name?(f[:name]) }
                      .map { |f| render.call(e, f) || render_field(naming, f) }

      # Now just print the full strings to pretty printf the struct
      puts <<~EOF
        $event_lambdas["#{e[:name]}"] = lambda { |defi|
          s = "{ "
          #{fields.join("\n  s << ', '\n  ")}
          s << " }"
        }
      EOF
    end
  end
end

# The statement that appends one field to the rendered payload. `be_class` is
# the FFI class for a field whose raw bytes mean something richer -- an enum, a
# bitmask, a struct -- and is absent for one that prints as itself.
def render_field(naming, field)
  name = field[:name]
  fc = field[:field_class]
  be_class = field[:metadata]&.[](:be_class)
  plain = %(s << "#{name}: \#{defi["#{name}"]}")
  return render_keyed(naming, name, field[:metadata]) if field[:metadata]&.key?(:key)

  case fc[:type]
  when 'integer_signed', 'integer_unsigned'
    if be_class
      render_named_integer(naming, name, fc, be_class)
    elsif fc[:preferred_display_base] == 16
      %(s << "#{name}: \#{"0x%016x" % defi["#{name}"]}")
    else
      plain
    end
  when 'double', 'single', 'enumeration_signed', 'enumeration_unsigned'
    plain
  when 'string', 'blob_static', 'blob_dynamic'
    be_class ? render_packed_struct(name, be_class) : %(s << "#{name}: \#{defi["#{name}"].inspect}")
  when 'array_dynamic', 'array_static'
    element = fc[:element_field_class]
    unless %w[integer_signed integer_unsigned].include?(element[:type])
      raise "Unsupported field type for array: #{element[:type]}"
    end

    if be_class
      render_named_integers(naming, name, element, be_class)
    elsif element[:preferred_display_base] == 16
      %{s << "#{name}: [ \#{defi["#{name}"].collect { |v| "0x%016x" % v }.join(", ")} ]"}
    else
      plain
    end
  else
    raise "Unsupported field type: #{fc[:type]}"
  end
end

# The text, inside a string literal, that names the integer `value`. A
# bitmask's value is a set of flags, so it renders as a list; a plain enum
# renders as the single name it stands for.
def named_integer(naming, value, field_class, be_class)
  names = "\#{#{be_class}.from_native(#{value}, nil)"
  naming.api.bitfield?(field_class[:cast_type]) ? %([ #{names}.join(", ")} ]) : "#{names}}"
end

def render_named_integer(naming, name, field_class, be_class)
  %(s << "#{name}: #{named_integer(naming, %(defi["#{name}"]), field_class, be_class)}")
end

def render_named_integers(naming, name, element_class, be_class)
  one = named_integer(naming, 'v', element_class, be_class)
  %{s << "#{name}: [ \#{defi["#{name}"].collect { |v| "#{one}" }.join(", ")} ]"}
end

# A struct traced as its raw bytes. A `_vals` field holds an array of them, so
# it is split on the struct's own size; anything else holds one, and an empty
# string means the traced pointer was null.
def render_packed_struct(name, be_class)
  if name.end_with?('_vals')
    %{s << "#{name}: [ \#{p = FFI::MemoryPointer.from_string(defi["#{name}"]); sz = #{be_class}.size; n = p.size / sz; (0...n).collect { |i| #{be_class}.new(p + i*sz).to_s}.join(", ")} ]"}
  else
    %{s << "#{name}: \#{defi["#{name}"].size > 0 ? #{be_class}.new(FFI::MemoryPointer.from_string(defi["#{name}"])) : nil}"}
  end
end

# A value typed by its key (InKeyedBy, OutKeyedBy), read by print_keyed_table.
def render_keyed(naming, name, metadata)
  mod = naming.module_name
  readers = %(#{mod}::KEYED.fetch("#{metadata[:key_type]}", {}))
  %(s << "#{name}: \#{#{mod}.keyed_to_s(#{readers}, defi["#{metadata[:key]}"], defi["#{name}"])}")
end

# The unpack directive of a scalar type, from its size and sign.
def unpack_directive(type)
  float = FFI_FLOAT_TYPE_MAP[type]
  return { 'ffi_type_float' => 'f', 'ffi_type_double' => 'd' }.fetch(float) if float

  directive = { 1 => 'c', 2 => 's', 4 => 'l', 8 => 'q' }.fetch(INT_SIZE_MAP.fetch(type))
  INT_SIGN_MAP.fetch(type) ? directive : directive.upcase
end

# How to read the value of one key: the unpack format of its bytes, whether it
# is an array, the class that names its values, and the `kind` of a value the
# backend reads itself (<MODULE>::KEYED_KINDS).
def keyed_reader(naming, types_by_name, row)
  api = naming.api
  type = row['type']
  struct = typedef_target(types_by_name, type)
  struct = nil unless api.struct_names.include?(struct)
  named = naming.scoped_class_name(struct || type) if struct || (api.enum_names + api.bitfield_names).include?(type)
  format = if row['string'] || struct then 'Z*'
           elsif row['pointer'] || api.object?(type) || type == 'uintptr_t' then 'J'
           else unpack_directive(type)
           end
  format += '*' if row['array'] && format != 'Z*'
  reader = [format.inspect, !!row['array'], named || 'nil']
  reader << row['kind'].to_sym.inspect if row['kind']
  "[#{reader.join(', ')}]"
end

# The table of a backend's keyed values, by key type then by the value of the
# key, and the code that reads them. `path` lists, for each key type, the rows
# of its keys grouped by version or extension: `name`, `type`, and `array`,
# `string`, `pointer` or `kind` when they apply. `value_of` gives the integer
# of a key's name, by default the key's enum class reads it when it loads. A
# table is by value: two names of one key read the same.
def print_keyed_table(naming, path, value_of: nil)
  value_of ||= ->(type, name) { "#{naming.scoped_class_name(type)}[#{name.to_sym.inspect}]" }
  mod = naming.module_name
  types_by_name = naming.api.types.to_h { |t| [t.name, t] }
  puts "#{mod}::KEYED = {"
  yaml_load_file_cached(path).each do |type, groups|
    readers = groups.values.flatten.to_h do |r|
      [value_of.call(type, r['name']), "#{keyed_reader(naming, types_by_name, r)}, # #{r['name']}"]
    end
    puts "  #{type.inspect} => {"
    readers.each { |value, reader| puts "    #{value} => #{reader}" if value }
    puts '  },'
  end
  puts '}.freeze'
  puts <<~EOF
    module #{mod}
      # The value of `key`, read from `bytes` as `readers` (KEYED) says.
      def self.keyed_to_s(readers, key, bytes)
        format, array, klass, kind = readers[key]
        return bytes.inspect if bytes.empty? || format.nil?

        v = keyed_values(bytes, format, klass, kind)
        return "[ \#{v.join(', ')} ]" if array

        klass || format != 'Z*' ? v.first : v.first.inspect
      end

      def self.keyed_values(bytes, format, klass, kind)
        if kind
          KEYED_KINDS.fetch(kind).call(bytes, format, klass)
        elsif klass.is_a?(Class)
          p = FFI::MemoryPointer.from_string(bytes)
          (bytes.size / klass.size).times.collect { |i| klass.new(p + (i * klass.size)).to_s }
        elsif klass.is_a?(FFI::Bitmask)
          bytes.unpack(format).collect { |val| "[ \#{klass.from_native(val, nil).join(', ')} ]" }
        elsif klass
          bytes.unpack(format).collect { |val| klass.from_native(val, nil) }
        elsif format.start_with?('J')
          bytes.unpack(format).collect { |val| format('0x%016x', val) }
        else
          bytes.unpack(format)
        end
      end
    end
  EOF
end
