# frozen_string_literal: true

# What the shared code generators need about OpenCL and the headers cannot say,
# read from the Khronos registry (cl.xml.patched):
#
#   functions        the functions traced, in registry order: `core` ones are
#                    found with dlsym, `extension` ones through
#                    clGetExtensionFunctionAddress.
#   constants        the value of every constant, by name: the keys of the
#                    keyed values and property lists (opencl_keyed.yaml).
#   enums, bitfields the value of each constant of each integer type the
#                    registry groups constants for: a <require comment="..."> block
#                    gives its constants to each type its comment names, a bitfield
#                    when the headers define the type as cl_bitfield
#
# Usage: gen_opencl_xml_yaml.rb cl.xml.patched opencl_api.yaml > opencl_xml.yaml
require 'nokogiri'
require 'yaml'

SRC_DIR = ENV.fetch('SRC_DIR', '.')
xml_path, api_path = ARGV

WINDOWS = /D3D|DX9/.freeze
VENDOR_EXT = /QCOM$|INTEL$|ARM$|APPLE$|IMG$|OCLICD$|PoCL$/.freeze

# Traced through clGetExtensionFunctionAddress(ForPlatform), per platform: the
# ICD loader exports no extension function, and the platform-less lookup at load
# can return NULL even where the platform provides it.
SUPPORTED_EXTENSIONS = YAML.load_file(File.join(SRC_DIR, 'supported_extensions.yaml'))

# Not looked up when the tracer loads. The clIcd*KHR are called by the loader on
# the drivers (cl_khr_icd), and the layer functions are the loader's.
ICD_AND_LAYER_FUNCTIONS = %w[
  clIcdGetPlatformIDsKHR clIcdGetFunctionAddressForPlatformKHR clIcdSetPlatformDispatchDataKHR
  clGetLayerInfo clInitLayer
].freeze

doc = Nokogiri::XML(File.read(xml_path))
commands = doc.xpath('//commands/command').to_h { |c| [c.at_xpath('proto/name').text, c] }

# Functions only experimental extensions require: the headers declare them only
# with CL_ENABLE_BETA_EXTENSIONS, and their signatures change between revisions.
experimental, final = doc.xpath('//extensions/extension').partition do |e|
  e['experimental'] == 'true' || e['provisional'] == 'true'
end
required = ->(nodes) { nodes.flat_map { |n| n.xpath('require/command').map { |c| c['name'] } } }
experimental_functions = required[experimental] - required[final] - required[doc.xpath('//feature')]

not_core = ICD_AND_LAYER_FUNCTIONS + SUPPORTED_EXTENSIONS + experimental_functions
core = commands.keys.reject { |n| n.match?(VENDOR_EXT) || n.match?(WINDOWS) || not_core.include?(n) }
extension = commands.keys & SUPPORTED_EXTENSIONS
unknown = SUPPORTED_EXTENSIONS - commands.keys
raise "supported_extensions.yaml names functions cl.xml does not: #{unknown.join(', ')}" unless unknown.empty?

# The constants of each integer type. A <require comment="..."> block gives
# its constants to each type its comment names ("cl_mem_flags and
# cl_svm_mem_flags - bitfield"). A name counts when the headers declare it and
# define no other type from it: this leaves out the extension names, the types
# of headers we do not extract, and the type of a field ("cl_uint
# host_cache_policy"). A type defined as cl_bitfield is a bitfield. Two groups
# name a type no header declares: the error codes, and the EXT affinity domains
# cl.xml.patch adds.
constants = doc.xpath('//enums/enum').to_h do |n|
  [n['name'], n['value'] || (n['bitpos'] && "(1 << #{n['bitpos']})")]
end
GROUP_TYPES = { 'Error codes' => %w[cl_errcode] }.freeze
EXTRA_TYPES = { 'cl_affinity_domain_ext' => 'cl_ulong' }.freeze
typedefs = YAML.load_file(api_path)['typedefs'].to_h { |t| [t['name'], t.dig('type', 'name')] }.merge(EXTRA_TYPES)
group_type = ->(n) { typedefs.key?(n) && !typedefs.value?(n) }
requires = doc.xpath('//feature/require').to_a + doc.xpath('//extensions/extension/require').to_a
groups = Hash.new { |h, k| h[k] = [] }
requires.each do |r|
  comment = r['comment'] or next
  types = GROUP_TYPES.fetch(comment) { comment.scan(/\bcl_\w+/).select(&group_type) }
  types.each { |t| groups[t] << r }
end
enums = {}
bitfields = {}
groups.each do |type, blocks|
  kind = typedefs[type] == 'cl_bitfield' ? bitfields : enums
  kind[type] = blocks.flat_map { |r| r.search('enum').map { |c| c['name'] } }.to_h { |v| [v, constants[v]] }
end

# The headers give the shared generators their signatures, so every traced
# function needs a header declaration.
undeclared = core + extension - YAML.load_file(api_path)['functions'].map { |f| f['name'] }
raise "traced but declared by no header: #{undeclared.join(', ')}" unless undeclared.empty?

puts({ 'functions' => { 'core' => core, 'extension' => extension },
       'constants' => constants, 'enums' => enums, 'bitfields' => bitfields }.to_yaml)
