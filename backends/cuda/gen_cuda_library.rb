require_relative 'gen_cuda_library_base'

# cuda declares a coredump flag the bindings must not carry.
def print_enum(naming, name, enum)
  print_enum_with_namespace(
    naming, name, enum,
    filter_members: ->(m) { m.name != 'CU_COREDUMP_LIGHTWEIGHT_FLAGS' }
  )
end

print_ffi_module(NAMING)

puts <<~EOF
  module CUDA
    CU_COMPUTE_ACCELERATED_TARGET_BASE = 0x10000
    CU_COMPUTE_FAMILY_TARGET_BASE = 0x20000
    CU_TENSOR_MAP_NUM_QWORDS = 16
    CU_IPC_HANDLE_SIZE = 64
    CUDA_IPC_HANDLE_SIZE = 64
    RESOURCE_ABI_EXTERNAL_BYTES = 48
    RESOURCE_ABI_BYTES = 40
    extend FFI::Library

EOF

print_handle_uuid_modules
puts

# CUdeviceptr is an address: it prints as one. Every other scalar typedef is
# the integer the headers give.
puts "  typedef :pointer, #{to_ffi_name('CUdeviceptr')}"
print_scalar_typedefs(API, skip: ->(name) { name == 'CUdeviceptr' })

# The scalar typedefs are printed above, before the enums and the layouts
# that use them.
print_typedefs(
  NAMING,
  enum: ->(name, t) { print_enum(NAMING, name, API.enum(t.type, opaque_ok: true) || t.type) },
  struct: ->(name, t) { print_struct_prepending_uuid(NAMING, name, API.struct(t.type)) },
  pointer: nil,
  scalar: nil
)

puts <<~EOF
  end
EOF
