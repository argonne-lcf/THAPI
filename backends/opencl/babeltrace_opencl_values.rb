# What the generated OpenCL event printers (babeltrace_opencl_lib.rb) need
# beyond the generated library: how a cl_version reads.
require_relative 'cl_library'

module CL
  # A cl_version packs major.minor.patch in 10, 10 and 12 bits.
  module VersionedName
    def to_s
      v = self[:version]
      "{ name: #{self[:name]}, version: #{v >> 22}.#{(v >> 12) & 0x3ff}.#{v & 0xfff} }"
    end
  end
  [NameVersion, NameVersionKhr].each { |named| named.prepend VersionedName }
end
