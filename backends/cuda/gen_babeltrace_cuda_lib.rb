require_relative 'gen_cuda_library_base'
require_relative '../../utils/gen_babeltrace_lib_helper'

print_babeltrace_lib(NAMING)
print_keyed_table(NAMING, File.join(SRC_DIR, 'cuda_keyed.yaml'))
