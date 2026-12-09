require_relative 'gen_opencl_library_base'
require_relative '../../utils/gen_babeltrace_lib_helper'

puts "require_relative 'babeltrace_opencl_values.rb'"
# The keys of a clGet*Info call are the registry's group of its `_info` type
# (a property-list type's group holds its values too). A name the registry
# gives no value is an alias cl.xml.patch removes.
info_keys = lambda do |type|
  OPENCL_XML['enums'][type]&.keys&.select { |n| OPENCL_XML['constants'][n] } if type.end_with?('_info')
end
print_keyed_table(NAMING, File.join(SRC_DIR, KEYED_TABLE),
                  value_of: ->(name) { constant_value(OPENCL_XML['constants'][name]) }, keys_of: info_keys)

# The fields whose type does not say how to print them.
render = lambda do |_event, field|
  name = field[:name]
  %(s << "#{name}: \#{CL::Errcode.from_native(defi["#{name}"], nil)}") if name == 'errcode_ret_val'
end

print_babeltrace_lib(NAMING, render: render)
