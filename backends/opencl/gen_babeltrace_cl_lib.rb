require_relative 'gen_opencl_library_base'
require_relative '../../utils/gen_babeltrace_lib_helper'

puts "require_relative 'babeltrace_opencl_values.rb'"
# The registry gives some keys two names (CL_PROGRAM_IL, CL_PROGRAM_IL_KHR).
print_keyed_table(NAMING, File.join(SRC_DIR, 'opencl_infos.yaml'),
                  value_of: ->(type, name) { constant_value(OPENCL_XML['enums'].fetch(type, {})[name]) })

# The fields whose type does not say how to print them.
render = lambda do |_event, field|
  name = field[:name]
  type = field[:field_class][:cast_type]
  if type.match?(/\Acl_device_partition_property(_ext)? \*\z/) && field[:field_class][:type] == 'array_dynamic'
    list = NAMING.scoped_class_name(type.delete_suffix(' *'))
    %(s << "#{name}: \#{CL::PARTITION_LISTS[#{list}].to_a(defi["#{name}"])}")
  elsif name == 'errcode_ret_val'
    %(s << "#{name}: \#{CL::Errcode.from_native(defi["#{name}"], nil)}")
  end
end

print_babeltrace_lib(NAMING, render: render)
