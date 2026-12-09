require_relative 'yaml_ast'
require_relative 'LTTng'

# The suffixes keyed by the direction symbol the AST generators pass around.
SUFFIXES = { start: START, stop: STOP }.freeze

# A meta-parameter's field is the same whichever event carries it; a direction
# says only which events those are. Prepending one is therefore a whole class
# definition.
module In
  def initialize(*args)
    super
    @lttng_in_type = @lttng_type
  end

  def lttng_in_type
    @lttng_in_type
  end
end

module Out
  def initialize(*args)
    super
    @lttng_out_type = @lttng_type
  end

  def lttng_out_type
    @lttng_out_type
  end
end

class MetaParameter
  attr_reader :name, :command, :lttng_type

  # What a pointer points at, for a meta-parameter that traces the pointee.
  # `void *` names no type, so say what the trace records: a run of bytes.
  def element_type(pointee)
    pointee.is_a?(YAMLCAst::Void) ? YAMLCAst::CustomType.new(name: 'uint8_t') : pointee
  end

  # Here rather than in each generator that walks these, so every caller asks
  # the direction question the same way.
  LTTNG_TYPE_BY_DIRECTION = { start: :lttng_in_type, stop: :lttng_out_type, nil => :lttng_type }.freeze

  def lttng_type_for(dir)
    send(LTTNG_TYPE_BY_DIRECTION.fetch(dir))
  end

  def initialize(command, name)
    @command = command
    @name = name
  end

  def lttng_in_type
    nil
  end

  def lttng_out_type
    nil
  end

  def check_for_null(expr, incl = true)
    MemberPath.prefixes(expr, incl: incl)
  end

  def sanitize_expression(expr, checks = check_for_null(expr, false), default = 0)
    if checks.empty?
      expr
    else
      "(#{checks.join(' && ')} ? #{expr} : #{default})"
    end
  end

  private

  # A parameter declared `T x[]` is a `T *x`, as C decays it.
  def decayed(type)
    type.is_a?(YAMLCAst::Array) && !type.length ? YAMLCAst::Pointer.new(type: type.type) : type
  end
end

class StringMetaParameter < MetaParameter
  def initialize(command, name, size = nil)
    super(command, name)
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = a.type
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)

    ev = LTTng::TracepointField.new
    if size
      s = command[size]
      raise "Invalid parameter: #{size} for #{command.name}!" unless s

      ev.macro = :ctf_sequence_text
      if s.type.is_a?(YAMLCAst::Pointer)
        checks = check_for_null("#{size}") + check_for_null("#{name}")
        sz = sanitize_expression("*#{size}", checks)
        st = "#{s.type.type}"
      else
        checks = check_for_null("#{name}")
        sz = sanitize_expression("#{size}", checks)
        st = "#{s.type}"
      end
      ev.type = 'char'
      ev.length = sz
      ev.length_type = st
    else
      ev.macro = :ctf_string
    end
    ev.name = "#{name}_val"
    ev.expression = sanitize_expression("#{name}")
    @lttng_type = ev
  end
end

class InString < StringMetaParameter
  prepend In
end

class OutString < StringMetaParameter
  prepend Out
end

class ReturnString < MetaParameter
  prepend Out

  def initialize(command)
    super(command, :result)
    raise 'Command does not return!' unless command.has_return_type?
    raise "Return type is not a pointer: #{command.type}!" unless command.type.is_a?(YAMLCAst::Pointer)

    ev = LTTng::TracepointField.new
    ev.macro = :ctf_string
    ev.name = "#{command.result_name}_val"
    ev.expression = command.result_name
    @lttng_type = ev
  end
end

class OutPtrString < MetaParameter
  prepend Out

  def initialize(command, name)
    super
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = a.type
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)

    ev = LTTng::TracepointField.new
    ev.macro = :ctf_string
    ev.name = "#{name}_val_val"
    ev.expression = sanitize_expression("*#{name}")
    @lttng_type = ev
  end
end

class ScalarMetaParameter < MetaParameter
  def initialize(command, name)
    super
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = a.type
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)

    lttngt = t.type.lttng_type(command.type_classes)
    lttngt.name = name + '_val'
    if lttngt.macro == :lttng_ust_field_fixed_length_blob
      # A pointer-to-struct scalar may be null, so record it as a variable-length
      # blob whose length collapses to 0 when the pointer is null.
      lttngt.macro = :lttng_ust_field_variable_length_blob
      lttngt.expression = sanitize_expression("#{name}")
      checks = check_for_null("#{name}")
      lttngt.length = sanitize_expression("#{lttngt.length}", checks)
      lttngt.length_type = 'size_t'
    else
      checks = check_for_null("#{name}")
      lttngt.expression = sanitize_expression("*#{name}", checks)
    end
    @lttng_type = lttngt
  end
end

class InOutScalar < ScalarMetaParameter
  prepend In
  prepend Out
end

class OutScalar < ScalarMetaParameter
  prepend Out
end

class InScalar < ScalarMetaParameter
  prepend In
end

# `count`, when given, names the parameter the call returns the number of
# elements in (clGetDeviceIDs' num_devices): an output array holds no more than
# that, whatever its capacity `size`.
class ArrayMetaParameter < MetaParameter
  attr_reader :size

  def initialize(command, name, size, count = nil)
    @size = size
    super(command, name)
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = decayed(a.type)
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)

    s = command[size]
    raise "Invalid parameter: #{size} for #{command.name}!" unless s

    if s.type.is_a?(YAMLCAst::Pointer)
      checks = check_for_null("#{size}") + check_for_null("#{name}")
      size = "*#{size}"
      size = "(#{size} < 0 ? 0 : (size_t)#{size})" if INT_SIGN_MAP["#{s.type.type}"]
      sz = sanitize_expression("#{size}", checks)
      st = INT_SIGN_MAP["#{s.type.type}"] ? 'size_t' : "#{s.type.type}"
    else
      checks = check_for_null("#{name}")
      size = "(#{size} < 0 ? 0 : (size_t)#{size})" if INT_SIGN_MAP["#{s.type}"]
      size = "(#{count} && *#{count} < #{size} ? *#{count} : #{size})" if count
      sz = sanitize_expression("#{size}", checks)
      st = INT_SIGN_MAP["#{s.type}"] ? 'size_t' : "#{s.type}"
    end
    y = YAMLCAst::Array.new(type: element_type(t.type))
    lttngt = y.lttng_type(command.type_classes, length: sz, length_type: st)
    lttngt.name = name + '_vals'
    lttngt.expression = sanitize_expression("#{name}")
    @lttng_type = lttngt
  end
end

class OutArray < ArrayMetaParameter
  prepend Out
end

# An input array an output depends on (the keys of OutKeyedPointees): recorded
# at entry and again at exit, next to the output.
class InOutArray < ArrayMetaParameter
  prepend In
  prepend Out
end

class InArray < ArrayMetaParameter
  prepend In
end

# A C local the tracer declares and fills itself, then passes to the tracepoint
# alongside the real arguments -- a declaration like any other, plus the C that
# computes it and the tracepoint whose block runs that C.
class TracepointParameter < YAMLCAst::Declaration
  attr_reader :fill, :dir

  def initialize(name:, type:, fill:, dir:)
    super(name: name, type: type)
    @fill = fill
    @dir = dir
  end
end

# A NULL-terminated array carries no count, so its length is walked at run time
# and shipped as a synthesized parameter. An output array can only be walked
# once the call has filled it.
module NullTerminated
  def initialize(command, name)
    sname = "_#{MemberPath.flatten(name)}_size"
    checks = check_for_null(name)
    fill = <<EOF
  #{sname} = 0;
  if(#{checks.join(' && ')}) {
    while(#{name}[#{sname}] != 0) {
      #{sname} += 2;
    }
    #{sname} ++;
  }
EOF
    command.tracepoint_parameters.push TracepointParameter.new(
      name: sname, type: YAMLCAst::CustomType.new(name: 'size_t'),
      fill: fill, dir: is_a?(Out) ? :stop : :start
    )
    # Command#[] searches the tracepoint parameters too, so the array below
    # resolves its size to the one just pushed.
    super(command, name, sname)
  end
end

class OutNullArray < OutArray
  prepend NullTerminated
end

class InNullArray < InArray
  prepend NullTerminated
end

class FixedArrayMetaParameter < MetaParameter
  attr_reader :size

  def initialize(command, name, size)
    @size = size
    super(command, name)
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = a.type
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)

    check_for_null("#{name}")
    y = YAMLCAst::Array.new(type: element_type(t.type))
    lttngt = y.lttng_type(command.type_classes, length: size, length_type: nil)
    lttngt.name = name + '_vals'
    lttngt.expression = sanitize_expression("#{name}")
    @lttng_type = lttngt
  end
end

class InFixedArray < FixedArrayMetaParameter
  prepend In
end

class OutFixedArray < FixedArrayMetaParameter
  prepend Out
end

class ArrayByRefMetaParameter < MetaParameter
  attr_reader :size

  def initialize(command, name, size)
    @size = size
    super(command, name)
    a = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless a

    t = a.type
    raise "Type is not a pointer: #{t}!" unless t.is_a?(YAMLCAst::Pointer)
    raise "Type is not a pointer to an array: #{t}!" unless t.type.is_a?(YAMLCAst::Pointer)

    s = command[size]
    raise "Invalid parameter: #{size} for #{command.name}!" unless s

    if s.type.is_a?(YAMLCAst::Pointer)
      checks = check_for_null("#{size}") + check_for_null("#{name}") + check_for_null("*#{name}")
      sz = sanitize_expression("*#{size}", checks)
      st = "#{s.type.type}"
    else
      checks = check_for_null("#{name}") + check_for_null("*#{name}")
      sz = sanitize_expression("#{size}", checks)
      st = "#{s.type}"
    end
    y = YAMLCAst::Array.new(type: element_type(t.type.type))
    lttngt = y.lttng_type(command.type_classes, length: sz, length_type: st)
    lttngt.name = name + '_val_vals'
    lttngt.expression = sanitize_expression("*#{name}")
    @lttng_type = lttngt
  end
end

class OutArrayByRef < ArrayByRefMetaParameter
  prepend Out
end

# A meta-parameter whose lttng field is given literally, slot by slot:
#
#   - [OutScalar, pStr]                      # a rule builds the field
#   - [OutLTTng, handle, lttng_ust_field_variable_length_blob,
#      handle_val, handle, size_t,
#      "handleType == CU_MEM_RANGE_HANDLE_TYPE_DMA_BUF_FD ? sizeof(int) : 0"]
#
# The length is a conditional on another argument (`handleType`), so no rule
# can compute it and the backend spells the row out. The bytes are still the
# parameter's own, so `blob_type` comes from the declaration, not the row.
class LTTngMetaParameter < MetaParameter
  def initialize(command, name, *args)
    decl = command[name]
    raise "Invalid parameter: #{name} for #{command.name}!" unless decl

    super(command, name)
    @lttng_type = LTTng::TracepointField.new(*args)
    @lttng_type.blob_type = decl.type.to_s if @lttng_type.blob?
  end
end

class OutLTTng < LTTngMetaParameter
  prepend Out
end

class InLTTng < LTTngMetaParameter
  prepend In
end

# A value whose type is set by the value of another parameter, its key:
# clGetDeviceInfo's param_value by param_name, cuPointerGetAttribute's data by
# attribute. The model names the field that holds the key, so a printer decodes
# the value with no knowledge of the function.
#
# The key of an input value is in the entry event already, as itself.
class InKeyedBy < MetaParameter
  attr_reader :value

  def initialize(command, value, key)
    super(command, key)
    @value = value
  end

  def key_field
    name
  end
end

# A property list: keys, each followed by its value, and a 0 after the last
# key (clCreateContext's properties). A key whose row in `table` has a
# `list_end` takes a list of values ended by that constant
# (CL_DEVICE_PARTITION_BY_COUNTS); the walk must know it, or it reads past the
# array. The list is keyed by itself: the printer names each value by its key.
class InPropertyList < InArray
  attr_reader :value

  def initialize(command, name, table)
    @value = name
    sname = "_#{name}_size"
    rows = keyed_rows(File.join(SRC_DIR, table)).fetch(command[name].type.type.name)
    cases = rows.select { |r| r['list_end'] }.map do |r|
      "case #{r['name']}:\n        while(#{name}[#{sname}++] != #{r['list_end']});\n        break;"
    end
    command.tracepoint_parameters.push TracepointParameter.new(
      name: sname, type: YAMLCAst::CustomType.new(name: 'size_t'), dir: :start, fill: <<C
  #{sname} = 0;
  if(#{name} != NULL) {
    while(#{name}[#{sname}] != 0) {
      switch(#{name}[#{sname}++]) {
      #{cases.join("\n      ")}
      default:
        #{sname}++; //value
        break;
      }
    }
    #{sname}++; //terminator
  }
C
    )
    super(command, name, sname)
  end

  def key_field
    lttng_type.name.to_s
  end
end

# A keyed output whose size the call does not give (hipPointerGetAttribute's
# data): recorded as large as the type its key names in `table`, the
# backend's keyed table (print_keyed_table).
class OutKeyedBlob < OutLTTng
  def initialize(command, name, key, table)
    rows = keyed_rows(File.join(SRC_DIR, table)).fetch(command[key].type.to_s).select { |r| r['type'] }
    size = "#{rows.map { |r| "#{key} == #{r['name']} ? sizeof(#{r['type']}) : " }.join}0"
    super(command, name, 'lttng_ust_field_variable_length_blob', "#{name}_val", name, 'size_t', size)
  end
end

# The same for an input value (cuMemPoolSetAttribute's value).
class InKeyedBlob < InLTTng
  def initialize(command, name, key, table)
    rows = keyed_rows(File.join(SRC_DIR, table)).fetch(command[key].type.to_s).select { |r| r['type'] }
    size = "#{rows.map { |r| "#{key} == #{r['name']} ? sizeof(#{r['type']}) : " }.join}0"
    super(command, name, 'lttng_ust_field_variable_length_blob', "#{name}_val", name, 'size_t', size)
  end
end

# The key of an output value is recorded again at exit, next to the value.
class OutKeyedBy < LTTngMetaParameter
  prepend Out

  attr_reader :value

  def initialize(command, value, key)
    @value = value
    super(command, key, 'ctf_integer_hex', command[key].type.to_s, "_#{key}", key)
  end

  def key_field
    "_#{name}"
  end
end

# An output array of pointers whose pointees the call fills
# (cuPointerGetAttributes' data): the pointees, gathered into one blob,
# `<name>_pointees`. Each is as large as the type its key (`key`, an array)
# names in `table`, or as its entry in `sizes`, the parameter that gives them
# (cuMemRangeGetAttributes' dataSizes). The blob is keyed by the key array.
class OutKeyedPointees < MetaParameter
  prepend Out

  attr_reader :value, :sizes

  BUFFER = 4096

  def initialize(command, name, count, key, table_or_sizes)
    super(command, key)
    @value = "#{name}_pointees"
    @sizes = table_or_sizes if command[table_or_sizes]
    each = if @sizes
             "#{@sizes}[_i]"
           else
             rows = keyed_rows(File.join(SRC_DIR, table_or_sizes)).fetch(command[key].type.type.name)
                                                                  .select { |r| r['type'] }
             "(#{rows.map { |r| "#{key}[_i] == #{r['name']} ? sizeof(#{r['type']}) : " }.join}0)"
           end
    buf = "_#{@value}"
    sname = "#{buf}_size"
    nulls = [name, key, @sizes].compact.map { |n| "#{n} != NULL" }.join(' && ')
    command.tracepoint_parameters.push TracepointParameter.new(
      name: buf, type: YAMLCAst::CustomType.new(name: 'uint8_t *'), dir: :stop, fill: <<C
  static __thread uint8_t #{buf}_buffer[#{BUFFER}];
  #{buf} = #{buf}_buffer;
C
    )
    command.tracepoint_parameters.push TracepointParameter.new(
      name: sname, type: YAMLCAst::CustomType.new(name: 'size_t'), dir: :stop, fill: <<C
  #{sname} = 0;
  if (#{nulls}) {
    for (size_t _i = 0; _i < (size_t)#{count}; _i++) {
      size_t _s = #{each};
      if (#{name}[_i] == NULL || #{sname} + _s > #{BUFFER})
        break;
      memcpy(#{buf} + #{sname}, #{name}[_i], _s);
      #{sname} += _s;
    }
  }
C
    )
    @lttng_type = LTTng::TracepointField.new('lttng_ust_field_variable_length_blob', @value, buf, 'size_t', sname)
  end

  def own_value?
    true
  end

  def key_field
    name
  end
end
