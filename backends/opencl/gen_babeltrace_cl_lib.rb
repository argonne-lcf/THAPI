require_relative 'gen_opencl_library_base'
require_relative '../../utils/gen_babeltrace_lib_helper'

puts "require_relative 'babeltrace_opencl_values.rb'"
print_keyed_table(NAMING, File.join(SRC_DIR, KEYED_TABLE),
                  value_of: ->(name) { constant_value(OPENCL_XML['constants'][name]) })

# The fields whose type does not say how to print them.
render = lambda do |_event, field|
  name = field[:name]
  %(s << "#{name}: \#{CL::Errcode.from_native(defi["#{name}"], nil)}") if name == 'errcode_ret_val'
end

print_babeltrace_lib(NAMING, render: render)
