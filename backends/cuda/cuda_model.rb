require 'set'
require_relative '../../utils/backend_model'

# CUdeviceptr is a device address carried in an integer, so it reads as hex
# rather than as a decimal that means nothing to anyone.
cuda_api = ApiModel.load_file('cuda_api.yaml', hex_ints: ['CUdeviceptr'])
cuda_exports_api = ApiModel.load_file('cuda_exports_api.yaml')

# The driver and its export tables are traced as one API: an export-table
# typedef can name a driver struct, so they have to be classified together.
API = (cuda_api + cuda_exports_api).register_ffi_types

CONTEXT = BackendContext.for(API, result_name: 'cuResult', init_functions: nil)

# The driver and its export tables are one API but two LTTng providers, so the
# commands are grouped by the provider that will carry them.
COMMANDS = build_command_index(
  { lttng_ust_cuda: cuda_api.functions, lttng_ust_cuda_exports: cuda_exports_api.functions },
  context: CONTEXT,
  spec: load_meta_parameters('cuda_meta_parameters.yaml', 'cuda_exports_meta_parameters.yaml')
)

CUDA_POINTER_NAMES = COMMANDS.pointer_names

dump_args = <<EOF
  _dump_kernel_args(f, kernelParams, extra);
EOF

%w[cuLaunchKernel
   cuLaunchKernel_ptsz
   cuLaunchKernelEx
   cuLaunchKernelEx_ptsz].each do |m|
  COMMANDS.add_prologue m, dump_args
end

dump_args = <<EOF
  _dump_kernel_args(f, kernelParams, NULL);
EOF

%w[cuLaunchCooperativeKernel
   cuLaunchCooperativeKernel_ptsz].each do |m|
  COMMANDS.add_prologue m, dump_args
end

dump_args = <<EOF
  if (nodeParams) {
    _dump_kernel_args(nodeParams->func, nodeParams->kernelParams, nodeParams->extra);
  }
EOF

%w[cuGraphAddKernelNode
   cuGraphExecKernelNodeSetParams].each do |m|
  COMMANDS.add_prologue m, dump_args
end

COMMANDS.add_prologue 'cuLaunchCooperativeKernelMultiDevice', <<EOF
  if (launchParamsList) {
    for( unsigned int _i = 0; _i < numDevices; _i++) {
      _dump_kernel_args(launchParamsList[_i].function, launchParamsList[_i].kernelParams, NULL);
    }
  }
EOF

COMMANDS.add_epilogue 'cuGraphKernelNodeGetParams', <<EOF
  if (_retval == CUDA_SUCCESS && nodeParams) {
    _dump_kernel_args(nodeParams->func, nodeParams->kernelParams, nodeParams->extra);
  }
EOF

# Profiling

profiling_start = lambda { |stream|
  <<EOF
  CUevent _hStart = NULL;
  if (_do_profile)
    _hStart = _create_record_event(#{stream});
EOF
}

# Kernel launches: the GPU's own timestamps when we have them (HES), else
# the cudaEvent pair
kernel_profiling_start = lambda { |stream, condition = 'true'|
  <<EOF
  CUevent _hStart = NULL;
  const int _hw = _do_hw_profile;
  if (_hw)
    _hw_profile_start();
  else if (_do_profile && #{condition})
    _hStart = _create_record_event(#{stream});
EOF
}

kernel_profiling_stop = lambda { |stream, condition = 'true'|
  <<EOF
  if (_hw)
    _hw_profile_stop(_retval);
  else if (_do_profile && #{condition})
    _event_profile(_retval, _hStart, #{stream});
EOF
}

profiling_start_no_stream = profiling_start.call('NULL')
profiling_start_hstream = profiling_start.call('hStream')
profiling_start_stream = profiling_start.call('stream')

profiling_stop = lambda { |stream|
  <<EOF
  if (_do_profile)
    _event_profile(_retval, _hStart, #{stream});
EOF
}

profiling_stop_no_stream = profiling_stop.call('NULL')
profiling_stop_hstream = profiling_stop.call('hStream')
profiling_stop_stream = profiling_stop.call('stream')

stream_commands = []
hstream_commands = []
no_stream_commands = []
mem_commands = COMMANDS.groups[:lttng_ust_cuda].select { |c| c.name.match(/cuMemcpy|cuMemset/) }
mem_stream_commands = mem_commands.select { |c| c.name.match(/Async/) }
mem_no_stream_commands = mem_commands - mem_stream_commands
hstream_commands += mem_stream_commands.collect(&:name)
no_stream_commands += mem_no_stream_commands.collect(&:name)

hstream_commands += %w[
  cuMemPrefetchAsync
  cuMemPrefetchAsync_ptsz
  cuLaunchHostFunc
  cuLaunchHostFunc_ptsz
  cuMemAllocAsync
  cuMemAllocAsync_ptsz
  cuMemAllocFromPoolAsync
  cuMemAllocFromPoolAsync_ptsz
  cuStreamAttachMemAsync
  cuStreamAttachMemAsync_ptsz
  cuMemFreeAsync
  cuMemFreeAsync_ptsz
  cuMemPrefetchBatchAsync
  cuMemPrefetchBatchAsync_ptsz
  cuMemDiscardAndPrefetchBatchAsync
  cuMemDiscardAndPrefetchBatchAsync_ptsz
  cuMemDiscardBatchAsync
  cuMemDiscardBatchAsync_ptsz
  cuMemPrefetchAsync_v2
  cuMemPrefetchAsync_v2_ptsz
]

stream_commands += COMMANDS.groups[:lttng_ust_cuda].select { |c| c.name.match(/cuStreamWaitValue|cuStreamWriteValue/) }
                                                   .collect(&:name)

stream_commands += %w[
  cuMemBatchDecompressAsync
  cuMemBatchDecompressAsync_ptsz
  cuSignalExternalSemaphoresAsync
  cuSignalExternalSemaphoresAsync_ptsz
  cuWaitExternalSemaphoresAsync
  cuWaitExternalSemaphoresAsync_ptsz
  cuStreamBatchMemOp
  cuStreamBatchMemOp_ptsz
  cuStreamBatchMemOp_v2
  cuStreamBatchMemOp_v2_ptsz
]

kernel_commands = %w[
  cuLaunchKernel
  cuLaunchKernel_ptsz
  cuLaunchCooperativeKernel
  cuLaunchCooperativeKernel_ptsz
  cuLaunchGridAsync
]
kernel_no_stream_commands = %w[cuLaunch cuLaunchGrid]
kernel_config_commands = %w[cuLaunchKernelEx cuLaunchKernelEx_ptsz]

kernel_commands.each do |m|
  COMMANDS.add_prologue m, kernel_profiling_start.call('hStream')
  COMMANDS.add_epilogue m, kernel_profiling_stop.call('hStream')
end

kernel_no_stream_commands.each do |m|
  COMMANDS.add_prologue m, kernel_profiling_start.call('NULL')
  COMMANDS.add_epilogue m, kernel_profiling_stop.call('NULL')
end

kernel_config_commands.each do |m|
  COMMANDS.add_prologue m, kernel_profiling_start.call('config->hStream', 'config')
  COMMANDS.add_epilogue m, kernel_profiling_stop.call('config->hStream', 'config')
end

hstream_commands.each do |m|
  COMMANDS.add_prologue m, profiling_start_hstream
  COMMANDS.add_epilogue m, profiling_stop_hstream
end

stream_commands.each do |m|
  COMMANDS.add_prologue m, profiling_start_stream
  COMMANDS.add_epilogue m, profiling_stop_stream
end

no_stream_commands.each do |m|
  COMMANDS.add_prologue m, profiling_start_no_stream
  COMMANDS.add_epilogue m, profiling_stop_no_stream
end

# if a context is to be destroyed we must attempt to get profiling event results
%w[cuCtxDestroy
   cuCtxDestroy_v2].each do |m|
  COMMANDS.add_prologue m, <<EOF
  if (ctx) {
    _context_event_cleanup(ctx);
  }
EOF
end

COMMANDS.add_epilogue 'cuDevicePrimaryCtxRetain', <<EOF
  if (_do_profile && _retval == CUDA_SUCCESS && *pctx) {
    _primary_context_retain(dev, *pctx);
  }
EOF

%w[cuDevicePrimaryCtxRelease_v2
   cuDevicePrimaryCtxRelease].each do |m|
  COMMANDS.add_prologue m, <<EOF
  if (_do_profile) {
    _primary_context_release(dev);
  }
EOF
end

%w[cuDevicePrimaryCtxReset_v2
   cuDevicePrimaryCtxReset].each do |m|
  COMMANDS.add_prologue m, <<EOF
  if (_do_profile) {
    _primary_context_reset(dev);
  }
EOF
end

# Export tracing
COMMANDS.add_epilogue 'cuGetExportTable', <<EOF
  if (_do_trace_export_tables && _retval == CUDA_SUCCESS) {
    const void *tmp = _wrap_and_cache_export_table(*ppExportTable, pExportTableId);
    *ppExportTable = tmp;
  }
EOF

COMMANDS.add_epilogue 'cuexp_tools_interface_of_kind', <<EOF
  if (_retval)
    _retval = _wrap_tools_interface(_retval, kind);
EOF

COMMANDS.add_epilogue 'cuexp_integrity_check', <<EOF
  if (_retval == CUDA_SUCCESS) {
    _fix_integrity_check(version, unixSeconds, pHash);
  }
EOF

COMMANDS.add_epilogue 'cuInit', <<EOF
  if (_retval == CUDA_SUCCESS) {
    _init_cuda();
  }
EOF

# cuGetProcAddress*
# Not an api.yaml: a plain name -> suffix -> versions map, used only here.
api_versions = yaml_load_file_cached('cuda_api_versions.yaml')
command_names = COMMANDS.groups[:lttng_ust_cuda].collect(&:name).to_set
pt_condition = '((flags & CU_GET_PROC_ADDRESS_PER_THREAD_DEFAULT_STREAM) && !(flags & CU_GET_PROC_ADDRESS_LEGACY_STREAM))'
normal_condition = '((flags & CU_GET_PROC_ADDRESS_LEGACY_STREAM) || !(flags & CU_GET_PROC_ADDRESS_PER_THREAD_DEFAULT_STREAM))'

register_proc_callbacks = lambda { |method|
  str = <<EOF
  const int pt_condition = #{pt_condition};
  const int normal_condition = #{normal_condition};
  if (_retval == CUDA_SUCCESS && cudaVersion > CUDA_VERSION) {
    fprintf(stderr, "THAPI: CUDA version %d is unsupported, could not wrap %s symbol\\n", cudaVersion, symbol);
  } else if (_retval == CUDA_SUCCESS && pfn && *pfn) {
EOF
  str << api_versions.map { |name, suffixes|
    suffixes.map { |suffix, versions|
      versions.map.with_index { |version, i|
        fullname = "#{name}#{"_v#{versions.size - i}" if versions.size - i > 1}#{suffix}"
        fullname = "#{name}_v2#{suffix}" unless command_names.include?(fullname)
        <<EOF
    if (tracepoint_enabled(lttng_ust_cuda, #{fullname}_#{START}) #{if suffixes.size > 1
                                                                     "&& #{suffix ? 'pt_condition' : 'normal_condition'} "
                                                                   end}&& cudaVersion >= #{version} && strcmp(symbol, "#{name}") == 0) {
      wrap_#{fullname}(pfn);
    }
EOF
      }
    }
  }.flatten.join(<<EOF)
    else
EOF
  str << <<EOF
  }
EOF

  COMMANDS.add_epilogue method, str
}

register_proc_callbacks.call('cuGetProcAddress')
register_proc_callbacks.call('cuGetProcAddress_v2')
