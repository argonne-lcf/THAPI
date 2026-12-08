require_relative 'gen_hip_library_base'
require_relative '../../utils/gen_babeltrace_lib_helper'

print_babeltrace_lib(NAMING)
print_keyed_table(NAMING, File.join(SRC_DIR, 'hip_keyed.yaml'))
