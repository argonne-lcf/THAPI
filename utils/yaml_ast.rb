require 'yaml'
require 'set'

# Where a generator's YAML inputs live. The build system passes this; the
# fallback is for running a generator by hand from the directory its inputs
# are in.
SRC_DIR = ENV['SRC_DIR'] || '.'

# The name at the end of a typedef chain: a header can alias a typedef again
# (CUDA_POINTER_ATTRIBUTE_P2P_TOKENS is CUDA_POINTER_ATTRIBUTE_P2P_TOKENS_v1).
def typedef_target(types_by_name, name)
  name = types_by_name[name].type.name while types_by_name[name]&.type.is_a?(YAMLCAst::CustomType)
  name
end

def yaml_load_file_cached(path)
  @yaml_cache ||= {}
  @yaml_cache[path] ||= YAML.load_file(path)
end

# Enumerators named as counts are not keys (CU_LAUNCH_ATTRIBUTE_MAX,
# ZET_VALUE_TYPE_FORCE_UINT32, CU_JIT_NUM_OPTIONS).
NOT_A_KEY = /(_MAX|_FORCE_UINT32|_NUM_OPTIONS|NumOptions)\z/

# The names of the enumerators the headers give a type, or nil when the type
# is not an enum.
def header_enumerators(api, type)
  types_by_name = api.types.to_h { |t| [t.name, t] }
  enum = types_by_name[typedef_target(types_by_name, type)]&.type
  return unless enum.is_a?(YAMLCAst::Enum)

  (enum.members || api.enums.find { |e| e.name == enum.name }&.members).to_a.map(&:name)
end

# A backend's keyed table (backends/*/*_keyed.yaml): for each key type, the
# rows of its keys, grouped by version or extension (flattened here). An array
# row whose type has its own section holds a property list of that type
# (`kind: list`) unless it says otherwise (`kind: keys`).
def keyed_rows(path)
  @keyed_rows ||= {}
  @keyed_rows[path] ||= begin
    table = yaml_load_file_cached(path).transform_values { |groups| groups.to_h.values.flatten }
    table.transform_values do |rows|
      rows.map { |r| r['array'] && !r['kind'] && table.key?(r['type']) ? r.merge('kind' => 'list') : r }
    end.freeze
  end
end

# The keyed table, once checked: every key of a key type has a row, and a key
# that takes no value has a row with only its name. `keys_of` gives a type's
# keys (by default the enumerators the headers give it; nil: the type is not
# checked), and `same_key` the identity of a key name (by default the name: two
# names of one value are one key).
def keyed_table(naming, path, keys_of: nil, same_key: nil)
  table = keyed_rows(path)
  keys_of ||= ->(type) { header_enumerators(naming.api, type) }
  same_key ||= ->(name) { name }
  missing = table.flat_map do |type, rows|
    have = rows.map { |r| same_key.call(r['name']) }
    keys_of.call(type).to_a.reject { |n| n.match?(NOT_A_KEY) || have.include?(same_key.call(n)) }
           .map { |n| "#{type} #{n}" }
  end
  raise "#{path}: no row for #{missing.join(', ')} (a key that takes no value: a row with only its name)" \
    unless missing.empty?

  table
end

module YAMLCAst
  class Type
    def volatile?
      @volatile
    end

    def const?
      @const
    end

    def restrict?
      @restrict
    end

    def initialize(const: nil, restrict: nil, volatile: nil)
      @const = const
      @restrict = restrict
      @volatile = volatile
    end

    def self.from_yaml_ast(node)
      KIND_MAP[node['kind']].from_yaml_ast(node)
    end
  end

  class Declaration
    attr_reader :name, :type, :init, :num_bits, :inline, :storage

    def inline?
      @inline
    end

    def initialize(type:, name: nil, init: nil, num_bits: nil, inline: nil, storage: nil)
      @name = name
      @type = type
      @init = init
      @num_bits = num_bits
      @inline = inline
      @storage = storage
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node['type'] = Type.from_yaml_ast(node['type'])
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end

    def to_s
      str = ''
      str << 'inline ' if inline?
      str << "#{storage} " if storage
      str << type.to_s(name)
      str << " = #{init}" if init
      str << " : #{num_bits}" if num_bits
      str
    end
  end

  class DirectType < Type
    attr_reader :name

    def initialize(name: nil, const: nil, restrict: nil, volatile: nil)
      @name = name
      super(const: const, restrict: restrict, volatile: volatile)
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node.delete('kind')
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end

    def full_name
      @name
    end

    def to_s(name = nil)
      str = ''
      str << 'const ' if const?
      str << 'restrict ' if restrict?
      str << 'volatile ' if volatile?
      str << "#{full_name}"
      str << " #{name}" if name
      str
    end
  end

  class Int < DirectType
  end

  class Void < DirectType
  end

  class Float < DirectType
  end

  class Char < DirectType
  end

  class Bool < DirectType
  end

  class Complex < DirectType
  end

  class Imaginary < DirectType
  end

  class CustomType < DirectType
  end

  # struct, union and enum are the same node: a C keyword, a name, and a braced
  # member list. They differ only in which class parses a member and how the
  # list is punctuated, so each subclass states those four facts and inherits
  # the rest.
  class CompositeType < DirectType
    attr_reader :members

    def initialize(name: nil, members: nil, const: nil, restrict: nil, volatile: nil)
      @members = members
      super(name: name, const: const, restrict: restrict, volatile: volatile)
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node.delete('kind')
      members = new_node['members']
      new_node['members'] = members.collect { |m| self::MEMBER_CLASS.from_yaml_ast(m) } if members
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end

    def full_name
      str = self.class::C_KEYWORD.dup
      str << " #{name}" if name
      str << " {#{members.join(self.class::MEMBER_SEPARATOR)}#{self.class::MEMBER_TERMINATOR}}" if members
      str
    end
  end

  class Struct < CompositeType
    C_KEYWORD = 'struct'
    MEMBER_CLASS = Declaration
    MEMBER_SEPARATOR = '; '
    MEMBER_TERMINATOR = ';'
  end

  class Union < CompositeType
    C_KEYWORD = 'union'
    MEMBER_CLASS = Declaration
    MEMBER_SEPARATOR = '; '
    MEMBER_TERMINATOR = ';'
  end

  class Enumerator
    attr_reader :name, :val

    def initialize(name:, val: nil)
      @name = name
      @val = val
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end

    def to_s
      str = "#{name}"
      str << " = #{val}" if val
      str
    end
  end

  class Enum < CompositeType
    C_KEYWORD = 'enum'
    MEMBER_CLASS = Enumerator
    MEMBER_SEPARATOR = ', '
    MEMBER_TERMINATOR = ''
  end

  class IndirectType < Type
    attr_reader :type

    def initialize(type: nil, const: nil, restrict: nil, volatile: nil)
      @type = type
      super(const: const, restrict: restrict, volatile: volatile)
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node.delete('kind')
      new_node['type'] = Type.from_yaml_ast(new_node['type']) if new_node['type']
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end
  end

  class Pointer < IndirectType
    def to_s(name = nil)
      str = '*'
      str << 'const ' if const?
      str << 'restrict ' if restrict?
      str << 'volatile ' if volatile?
      str << "#{name}" if name
      str =
        case type
        when Function, Array
          "(#{str})"
        else
          str
        end
      if type
        type.to_s(str)
      else
        str
      end
    end
  end

  class Array < IndirectType
    attr_reader :length

    def initialize(type: nil, length: nil, restrict: nil)
      @length = length
      super(type: type, restrict: restrict)
    end

    def to_s(name = nil)
      str = "#{name}[#{length}]"
      if type
        type.to_s(str)
      else
        str
      end
    end
  end

  class Function < IndirectType
    attr_reader :params, :var_args, :name

    def var_args?
      @var_args
    end

    def initialize(type: nil, params: nil, var_args: nil)
      @params = params
      @var_args = var_args
      super(type: type)
    end

    def self.from_yaml_ast(node)
      new_node = node.dup
      new_node.delete('kind')
      new_node['type'] = Type.from_yaml_ast(new_node['type']) if new_node['type']
      new_node['params'] = new_node['params'].collect { |p| Declaration.from_yaml_ast(p) } if new_node['params']
      new_node.transform_keys!(&:to_sym)
      new(**new_node)
    end

    def to_s(name = nil, no_types = false)
      str = ''
      if params
        str << if params.empty?
                 'void'
               elsif no_types
                 params.collect(&:name).join(', ')
               else
                 params.join(', ')
               end
      end
      str << ', ...' if var_args?
      str = "#{name}(#{str})"
      if type
        type.to_s(str)
      else
        str
      end
    end
  end

  KIND_MAP = {
    'int' => Int,
    'void' => Void,
    'float' => Float,
    'char' => Char,
    'bool' => Bool,
    'complex' => Complex,
    'imaginary' => Imaginary,
    'custom_type' => CustomType,
    'struct' => Struct,
    'union' => Union,
    'enum' => Enum,
    'pointer' => Pointer,
    'array' => Array,
    'function' => Function,
    'declaration' => Declaration,
  }

  # Parse an api.yaml into its five lists of AST nodes, keyed as the file keys
  # them. A header that declares no unions simply has no 'unions' key, so a
  # list the file omits is absent rather than empty -- ApiModel, which is what
  # callers actually want, supplies the defaults.
  def self.load_file(path)
    from_yaml_ast(yaml_load_file_cached(path))
  end

  def self.from_yaml_ast(ast)
    res = {}
    ast.each do |k, v|
      case k
      when 'typedefs'
        res[k] = v.collect { |d| Declaration.from_yaml_ast(d) }
      when 'functions'
        res[k] = v.collect do |d|
          new_d = {}
          new_d['name'] = d['name']
          new_d['type'] = { 'kind' => 'function', 'type' => d['type'], 'params' => d['params'], 'var_args' => d['var_args'] }
          new_d['inline'] = d['inline']
          new_d['storage'] = d['storage']
          Declaration.from_yaml_ast(new_d)
        end
      else
        res[k] = v.collect { |s| KIND_MAP[k.chomp('s')].from_yaml_ast(s) }
      end
    end
    res
  end
end

def transitive_closure(types, arr)
  sz = arr.size
  loop do
    arr.concat(types.filter_map do |t|
      t.name if t.type.is_a?(YAMLCAst::CustomType) && arr.include?(t.type.name)
    end).uniq!
    break if sz == arr.size

    sz = arr.size
  end
  arr
end

def transitive_closure_map(types, map)
  sz = map.size
  loop do
    types.select do |t|
      t.type.is_a?(YAMLCAst::CustomType) && map.include?(t.type.name)
    end.each { |t| map[t.name] = map[t.type.name] }
    break if sz == map.size

    sz = map.size
  end
end

def find_types(types, cast_type, arr = nil)
  res = types.select { |t| t.type.is_a? cast_type }.collect { |t| t.name }
  if arr
    arr.concat res
    res = arr
  end
  transitive_closure(types, res)
end

def find_types_map(types, cast_type, map)
  types.select { |t| t.type.is_a? cast_type }.each do |t|
    map[t.name] = map[t.type.name]
  end
  transitive_closure_map(types, map)
end

# Those are c types and standard library types.
# We don't keep those part of the AST.
# Some are platform dependent. TODO add platform target.

# signed, size, ffi_type
INT_TYPE_MAP = {
  'char' => [false, 1, 'ffi_type_sint8'],
  'unsigned char' => [false, 1, 'ffi_type_uint8'],
  'short' => [true, 2, 'ffi_type_sint16'],
  'unsigned short' => [false, 2, 'ffi_type_uint16'],
  'short int' => [true, 2, 'ffi_type_sint16'],
  'unsigned short int' => [false, 2, 'ffi_type_uint16'],
  'int' => [true, 4, 'ffi_type_sint32'],
  'unsigned int' => [false, 4, 'ffi_type_uint32'],
  'long' => [true, 8, 'ffi_type_sint64'],
  'unsigned long' => [false, 8, 'ffi_type_uint64'],
  'long int' => [true, 8, 'ffi_type_sint64'],
  'unsigned long int' => [false, 8, 'ffi_type_uint64'],
  'long long' => [true, 8, 'ffi_type_sint64'],
  'unsigned long long' => [false, 8, 'ffi_type_uint64'],
  'long long int' => [true, 8, 'ffi_type_sint64'],
  'unsigned long long int' => [false, 8, 'ffi_type_uint64'],
  'int8_t' => [true, 1, 'ffi_type_sint8'],
  'uint8_t' => [false, 1, 'ffi_type_uint8'],
  'int16_t' => [true, 2, 'ffi_type_sint16'],
  'uint16_t' => [false, 2, 'ffi_type_uint16'],
  'int32_t' => [true, 4, 'ffi_type_sint32'],
  'uint32_t' => [false, 4, 'ffi_type_uint32'],
  'int64_t' => [true, 8, 'ffi_type_sint64'],
  'uint64_t' => [false, 8, 'ffi_type_uint64'],
  'ssize_t' => [true, 8, 'ffi_type_pointer'],
  'size_t' => [false, 8, 'ffi_type_pointer'],
  'intptr_t' => [true, 8, 'ffi_type_pointer'],
  'uintptr_t' => [false, 8, 'ffi_type_pointer'],
  '_Bool' => [false, 1, 'ffi_type_uint8'],
}

INT_SIGN_MAP = INT_TYPE_MAP.map { |k, v| [k, v[0]] }.to_h
INT_SIZE_MAP = INT_TYPE_MAP.map { |k, v| [k, v[1]] }.to_h

FFI_INT_TYPE_MAP = INT_TYPE_MAP.map { |k, v| [k, v[2]] }.to_h
INT_TYPES = INT_TYPE_MAP.keys

# The C names for a byte. A buffer of these is binary data -- an opaque payload
# or a packed struct -- rather than a run of numbers worth printing, so it is
# recorded as raw bytes. An API's own typedefs of them are found transitively.
BYTE_TYPES = %w[
  uint8_t
  int8_t
].freeze

# Integer types the tracer logs in hex rather than decimal. An API can name
# more of its own -- see ApiModel's hex_ints.
HEX_INT_TYPES = %w[
  intptr_t
  uintptr_t
].freeze

FFI_FLOAT_TYPE_MAP = {
  'float' => 'ffi_type_float',
  'double' => 'ffi_type_double',
}

FFI_TYPE_MAP = {}

# A typedef of pointer-to-struct is an opaque handle -- an "object" -- rather
# than a pointer the tracer should dereference.
#
# The struct is not always named directly: headers also spell it in two steps,
#   typedef struct _Foo Foo;   typedef Foo *Foo_t;
# which puts a CustomType between the pointer and the struct. Resolve those
# aliases through `types` so both spellings classify the same way; otherwise
# Foo_t classifies as a plain pointer.
def object_typedef?(t, types)
  return false unless t.type.is_a?(YAMLCAst::Pointer)

  target = t.type.type
  seen = Set.new
  while target.is_a?(YAMLCAst::CustomType) && seen.add?(target.name)
    aliased = types.find { |x| x.name == target.name }
    break unless aliased

    target = aliased.type
  end
  target.is_a?(YAMLCAst::Struct)
end

# How one API's typedef names sort into the categories the tracer generators
# care about.
#
# `integers` starts from the fixed C scalar names rather than being purely the
# API's own: a typedef chain bottoms out in `int` or `uint32_t`, so the
# category has to contain both to answer "is this an integer?" in one lookup.
TypeClasses = Struct.new(:objects, :integers, :hex_ints, :enums, :structs, :unions, :pointers,
                         :bytes, :floats, keyword_init: true) do
  # The one category a typedef name falls into, or nil when this API never
  # names it. The order is the answer: an object typedef is a pointer under the
  # hood and a hex int is an integer, so the more specific category has to win.
  # The categories are otherwise disjoint across all seven parsed APIs, so
  # nothing below the first match can also apply.
  def category_of(name)
    case name
    when *objects, *pointers then :address
    when *hex_ints then :hex_int
    when *integers then :integer
    when *enums then :enum
    when *structs, *unions then :aggregate
    when *floats then :float
    end
  end

  # The category an ARRAY of `name` falls into. A run of bytes is binary data --
  # an opaque buffer, or a struct in its packed form -- so it records as raw
  # bytes exactly as an aggregate does. One byte on its own is just a number,
  # which is why this answer differs from category_of's.
  def array_category_of(name)
    bytes.include?(name) ? :aggregate : category_of(name)
  end

  def aggregate?(name)
    category_of(name) == :aggregate
  end
end

# `hex_ints` are the API's own integer types to log in hex, on top of the ones
# every API shares.
def find_all_types(types, hex_ints: [])
  objects = transitive_closure(types, types.filter_map { |t| t.name if object_typedef?(t, types) })
  # Int and Char share one category, and the char pass closes over the list the
  # int pass produced, so a typedef aliasing either resolves the same way.
  integers = find_types(types, YAMLCAst::Int, INT_TYPES.dup)
  integers = find_types(types, YAMLCAst::Char, integers)
  pointers = types.filter_map do |t|
    t.name if (t.type.is_a?(YAMLCAst::Pointer) && !object_typedef?(t, types)) || t.type.is_a?(YAMLCAst::Function)
  end

  TypeClasses.new(
    objects: objects, integers: integers, pointers: pointers,
    hex_ints: HEX_INT_TYPES + hex_ints,
    bytes: transitive_closure(types, BYTE_TYPES.dup),
    enums: find_types(types, YAMLCAst::Enum),
    structs: find_types(types, YAMLCAst::Struct),
    unions: find_types(types, YAMLCAst::Union),
    floats: find_types(types, YAMLCAst::Float)
  ).each_pair { |_, v| v.freeze }.freeze
end

# Each struct typedef mapped to its member list, so a meta-parameter naming
# `a->b` can be resolved to b's declaration. The layout is either inline on the
# typedef or carried by a separately declared struct of the same name.
def find_struct_map(types, structs)
  struct_map = {}
  types.select { |t| t.type.is_a? YAMLCAst::Struct }.each do |t|
    if t.type.members
      struct_map[t.name] = t.type.members
    else
      mapped = structs.find { |str| str.name == t.type.name }
      struct_map[t.name] = mapped.members if mapped
    end
  end
  transitive_closure_map(types, struct_map)
  struct_map
end

def gen_ffi_type_map(types, type_classes)
  find_types_map(types, YAMLCAst::Int, INT_SIGN_MAP)
  find_types_map(types, YAMLCAst::Int, INT_SIZE_MAP)
  find_types_map(types, YAMLCAst::Int, FFI_INT_TYPE_MAP)

  find_types_map(types, YAMLCAst::Char, INT_SIGN_MAP)
  find_types_map(types, YAMLCAst::Char, INT_SIZE_MAP)
  find_types_map(types, YAMLCAst::Char, FFI_INT_TYPE_MAP)

  find_types_map(types, YAMLCAst::Float, FFI_FLOAT_TYPE_MAP)
  FFI_TYPE_MAP.merge!(FFI_INT_TYPE_MAP, FFI_FLOAT_TYPE_MAP)
  type_classes.objects.each do |o|
    FFI_TYPE_MAP[o] = 'ffi_type_pointer'
    INT_SIZE_MAP[o] = 8
    INT_SIGN_MAP[o] = false
  end
  # Debatable
  type_classes.enums.each do |e|
    FFI_TYPE_MAP[e] = 'ffi_type_sint32'
    INT_SIZE_MAP[e] = 4
    INT_SIGN_MAP[e] = true
  end
  type_classes.pointers.each do |p|
    FFI_TYPE_MAP[p] = 'ffi_type_pointer'
    INT_SIZE_MAP[p] = 8
    INT_SIGN_MAP[p] = false
  end
end
