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

# A value typed by its key (InKeyedBy, OutKeyedBy, InPropertyList), read by
# print_keyed_table: one value, a value per key of another array, or a
# property list.
def render_keyed(naming, name, metadata)
  mod = naming.module_name
  # The table of the key's type, or of a type it is a typedef of
  # (CUstreamAttrID is CUlaunchAttributeID).
  types_by_name = naming.api.types.to_h { |t| [t.name, t] }
  chain = [metadata[:key_type]]
  chain << types_by_name[chain.last].type.name while types_by_name[chain.last]&.type.is_a?(YAMLCAst::CustomType)
  table = ->(t) { %(#{mod}::#{t}.values_at(*#{chain.inspect}).compact.first || {}) }
  readers = table.call('KEYED')
  key = %(defi["#{metadata[:key]}"])
  value = %(defi["#{name}"])
  text = if metadata[:key] == name
           %([ \#{#{mod}.keyed_list(#{readers}, #{table.call('KEY_NAMES')}, #{value}).join(", ")} ])
         elsif metadata[:be_class]
           %(\#{#{mod}.keyed_member(#{table.call('KEYED_MEMBERS')}, #{key}, #{value}, #{metadata[:be_class]})})
         elsif metadata[:pairs] && value_blob?(metadata)
           sizes = metadata[:sizes] ? %(defi["#{metadata[:sizes]}"]) : 'nil'
           %([ \#{#{mod}.keyed_pointees(#{readers}, #{key}, #{value}, #{sizes}).join(", ")} ])
         elsif metadata[:pairs]
           %([ \#{#{key}.zip(#{value}).collect { |k, v| #{mod}.keyed_word(#{readers}, k, v) }.join(", ")} ])
         else
           %(\#{#{mod}.keyed_to_s(#{readers}, #{key}, #{value})})
         end
  %(s << "#{name}: #{text}")
end

# A keyed value recorded as gathered bytes (OutKeyedPointees), not as words.
def value_blob?(metadata)
  metadata[:blob]
end

# The unpack directive of a scalar type, from its size and sign.
def unpack_directive(type)
  float = FFI_FLOAT_TYPE_MAP[type]
  return { 'ffi_type_float' => 'f', 'ffi_type_double' => 'd' }.fetch(float) if float

  return unless INT_SIZE_MAP.key?(type)

  directive = { 1 => 'c', 2 => 's', 4 => 'l', 8 => 'q' }.fetch(INT_SIZE_MAP[type])
  INT_SIGN_MAP.fetch(type) ? directive : directive.upcase
end

# How to read the value of one key: the unpack format of its bytes, whether it
# is an array, the class that names its values, the `kind` of a value that
# holds keys of the row's type (`keys`, or a property list: `list`), and the
# terminator of a key that takes a list in a property list (`list_end`).
def keyed_reader(naming, types_by_name, row, value_of)
  api = naming.api
  type = row['type']
  struct = typedef_target(types_by_name, type)
  struct = nil unless api.struct_names.include?(struct)
  named = struct || (api.enum_names + api.bitfield_names).include?(type)
  format = if row['string'] || struct then 'Z*'
           elsif row['pointer'] || api.object?(type) || type == 'uintptr_t' then 'J'
           else unpack_directive(type) || ('q' if named)
           end
  raise "#{row['name']}: no way to read a #{type}" unless format

  format += '*' if row['array'] && format != 'Z*'
  klass = if row['kind'] then type.inspect
          elsif named then naming.scoped_class_name(struct || type)
          else 'nil'
          end
  reader = [format.inspect, !!row['array'], klass, row['kind'] ? row['kind'].to_sym.inspect : 'nil']
  reader << "[#{value_of.call(row['list_end'])}, #{row['list_end'].inspect}]" if row['list_end']
  "[#{reader.join(', ')}]"
end

# The table of a backend's keyed values, by key type then by the value of the
# key, and the code that reads them. `path` lists, for each key type, the rows
# of its keys grouped by version or extension: `name`, `type`, and `array`,
# `string`, `pointer` or `kind` when they apply. `value_of` gives the integer
# of a key's name, by default the key's enum class reads it when it loads. A
# table is by value: two names of one key read the same.
def print_keyed_table(naming, path, value_of: nil)
  mod = naming.module_name
  types_by_name = naming.api.types.to_h { |t| [t.name, t] }
  # A `member` row names a union member (print_keyed_unions), not a type.
  rows = yaml_load_file_cached(path).transform_values { |groups| groups.values.flatten }
  table = rows.transform_values { |rs| rs.select { |r| r['type'] } }
  members = rows.transform_values { |rs| rs.select { |r| r['member'] } }.reject { |_, rs| rs.empty? }
  # By default the key's enum class reads the name when the library loads.
  key_value = lambda do |type, name|
    value_of ? value_of.call(name) : "#{naming.scoped_class_name(type)}[#{name.to_sym.inspect}]"
  end
  # By value: two names of one key (CL_PROGRAM_IL, CL_PROGRAM_IL_KHR) read the same.
  by_value = table.to_h do |type, rows|
    [type, rows.to_h do |r|
      value = key_value.call(type, r['name'])
      raise "#{r['name']}: no value" unless value

      [value, r]
    end]
  end
  puts "#{mod}::KEYED = {"
  by_value.each do |type, rows|
    puts "  #{type.inspect} => {"
    rows.each { |value, r| puts "    #{value} => #{keyed_reader(naming, types_by_name, r, value_of)}, # #{r['name']}" }
    puts '  },'
  end
  puts '}.freeze'
  puts "#{mod}::KEY_NAMES = {"
  by_value.each do |type, rs|
    puts "  #{type.inspect} => { #{rs.map { |value, r| "#{value} => #{r['name'].inspect}" }.join(', ')} },"
  end
  puts '}.freeze'
  puts "#{mod}::KEYED_MEMBERS = {"
  members.each do |type, rs|
    pairs = rs.map { |r| "#{key_value.call(type, r['name'])} => #{r['member'].to_sym.inspect}" }
    puts "  #{type.inspect} => { #{pairs.join(', ')} },"
  end
  puts '}.freeze'
  puts <<~EOF
    module #{mod}
      # The value of `key`, read from `bytes` as `readers` (KEYED) says.
      def self.keyed_to_s(readers, key, bytes)
        bytes = bytes.pack('C*') if bytes.is_a?(Array)
        format, array, klass, kind = readers[key]
        return bytes.inspect if bytes.empty? || format.nil?

        v = keyed_values(bytes, format, klass, kind)
        return "[ \#{v.join(', ')} ]" if array

        klass || format != 'Z*' ? v.first : v.first.inspect
      end

      def self.keyed_values(bytes, format, klass, kind)
        if kind == :list
          keyed_list(KEYED.fetch(klass, {}), KEY_NAMES.fetch(klass, {}), bytes.unpack(format))
        elsif kind == :keys
          bytes.unpack(format).collect { |val| KEY_NAMES.fetch(klass, {})[val] || val }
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

      # A union selected by its key (cuStreamGetAttribute's value, by attr):
      # the member the key names, or every member.
      def self.keyed_member(members, key, bytes, klass)
        return bytes.inspect if bytes.empty?

        union = klass.new(FFI::MemoryPointer.from_string(bytes))
        member = members[key]
        member ? union[member].to_s : union.to_s
      end

      # The values an array of pointers pointed to, gathered (OutKeyedPointees):
      # each as large as `sizes` says, or as the type its key names.
      def self.keyed_pointees(readers, keys, bytes, sizes)
        offset = 0
        keys.each_with_index.collect do |key, i|
          size = sizes ? sizes[i] : keyed_size(readers[key])
          chunk = bytes.byteslice(offset, size) || ''
          offset += size
          readers.key?(key) && chunk.bytesize == size ? keyed_to_s(readers, key, chunk) : chunk.inspect
        end
      end

      # The size of what a reader reads (0 for a key the table lacks).
      def self.keyed_size(reader)
        return 0 unless reader

        format, _, klass = reader
        return klass.size if klass.is_a?(Class)

        { 'c' => 1, 's' => 2, 'l' => 4, 'q' => 8, 'j' => 8, 'f' => 4, 'd' => 8 }.fetch(format[0].downcase, 0)
      end

      # One value of a property list or of an option array: an integer word.
      def self.keyed_word(readers, key, word)
        readers.key?(key) ? keyed_to_s(readers, key, [word & KEYED_MASK64].pack('Q')) : word
      end

      # A property list: each key, by name, then its value or its list of
      # values and the list's terminator, then the 0 that ends the list.
      # Terminators compare on 64 bits: a list is traced signed or unsigned.
      def self.keyed_list(readers, names, vals)
        res = []
        idx = 0
        while idx < vals.size
          key = vals[idx]
          return res.push(0).concat(vals[(idx + 1)..]) if key.zero?

          res << (names[key] || key)
          idx += 1
          last = readers.fetch(key, [])[4]
          if last
            len = vals[idx..].index { |v| (v & KEYED_MASK64) == (last[0] & KEYED_MASK64) } || (vals.size - idx)
            res.concat(vals[idx, len].collect { |v| keyed_word(readers, key, v) })
            res << last[1] if idx + len < vals.size
            idx += len + 1
          elsif idx < vals.size
            res << keyed_word(readers, key, vals[idx])
            idx += 1
          end
        end
        res
      end
      KEYED_MASK64 = (1 << 64) - 1
    end
  EOF
end
