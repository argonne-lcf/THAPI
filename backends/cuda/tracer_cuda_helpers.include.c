#include "tracer_init_utils.h"
#include <stdint.h>
#include <unistd.h>

#ifdef THAPI_USE_DESTRUCTORS
#define THAPI_ATTRIBUTE_DESTRUCTOR __attribute__((destructor))
#else
#define THAPI_ATTRIBUTE_DESTRUCTOR
#endif

static void _log_export(CUuuid *pExportTableId, size_t exportOffset) {
  tracepoint(lttng_ust_cuda_exports, export_called, pExportTableId, exportOffset);
}

#if defined(__aarch64__)
#define WRAPPER_SIZE 0x70
#else
#define WRAPPER_SIZE 0x50
#endif

#if defined(__x86_64__)
union _ptr_u {
  intptr_t ptr;
  unsigned char s[8];
};

static void
_wrap_export(void *func, CUuuid *pExportTableId, size_t offset, void **pDestTable, void *pDest) {
  union _ptr_u f = {.ptr = (intptr_t)func};
  union _ptr_u u = {.ptr = (intptr_t)pExportTableId};
  union _ptr_u o = {.ptr = (intptr_t)offset};
  union _ptr_u l = {.ptr = (intptr_t)&_log_export};
  /*
     0:	57                   	push   %rdi
     1:	56                   	push   %rsi
     2:	52                   	push   %rdx
     3:	51                   	push   %rcx
     4:	41 50                	push   %r8
     6:	41 51                	push   %r9
     8:	41 52                	push   %r10
     a:	41 53                	push   %r11
     c:	48 83 ec 08          	sub    $0x8,%rsp
    10:	48 b8 f0 ee db ea 0d 	movabs $0xdeadbeef0,%rax
    17:	00 00 00
    1a:	48 bf f1 ee db ea 0d 	movabs $0xdeadbeef1,%rdi
    21:	00 00 00
    24:	48 be f2 ee db ea 0d 	movabs $0xdeadbeef2,%rsi
    2b:	00 00 00
    2e:	ff d0                	callq  *%rax
    30:	48 83 c4 08          	add    $0x8,%rsp
    34:	41 5b                	pop    %r11
    36:	41 5a                	pop    %r10
    38:	41 59                	pop    %r9
    3a:	41 58                	pop    %r8
    3c:	59                   	pop    %rcx
    3d:	5a                   	pop    %rdx
    3e:	5e                   	pop    %rsi
    3f:	5f                   	pop    %rdi
    40:	48 b8 f4 ee db ea 0d 	movabs $0xdeadbeef4,%rax
    47:	00 00 00
    4a:	ff e0                	jmpq   *%rax

     The caller's call and the 8 pushes leave %rsp 8 bytes off a 16-byte
     boundary; the sub/add keep the call to _log_export ABI-aligned.
  */

  unsigned char code[] = {
      /* Saving registers */
      0x57, 0x56, 0x52, 0x51, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
      /* Aligning the stack */
      0x48, 0x83, 0xec, 0x08,
      /* Calling _log_export */
      0x48, 0xb8, l.s[0], l.s[1], l.s[2], l.s[3], l.s[4], l.s[5], l.s[6], l.s[7], 0x48, 0xbf,
      u.s[0], u.s[1], u.s[2], u.s[3], u.s[4], u.s[5], u.s[6], u.s[7], 0x48, 0xbe, o.s[0], o.s[1],
      o.s[2], o.s[3], o.s[4], o.s[5], o.s[6], o.s[7], 0xff, 0xd0,
      /* Restoring the stack and registers */
      0x48, 0x83, 0xc4, 0x08, 0x41, 0x5b, 0x41, 0x5a, 0x41, 0x59, 0x41, 0x58, 0x59, 0x5a, 0x5e,
      0x5f,
      /* Call original export */
      0x48, 0xb8, f.s[0], f.s[1], f.s[2], f.s[3], f.s[4], f.s[5], f.s[6], f.s[7], 0xff, 0xe0};

  _Static_assert(sizeof(code) <= WRAPPER_SIZE, "export wrapper too large");
  memcpy(pDest, code, sizeof(code));
  *pDestTable = pDest;
}
#elif defined(__aarch64__)
static void
_wrap_export(void *func, CUuuid *pExportTableId, size_t offset, void **pDestTable, void *pDest) {
  /*
     0:	a9ba7bfd 	stp	x29, x30, [sp, #-96]!
     4:	910003fd 	mov	x29, sp
     8:	a90107e0 	stp	x0, x1, [sp, #16]
     c:	a9020fe2 	stp	x2, x3, [sp, #32]
    10:	a90317e4 	stp	x4, x5, [sp, #48]
    14:	a9041fe6 	stp	x6, x7, [sp, #64]
    18:	f9002be8 	str	x8, [sp, #80]
    1c:	580001a0 	ldr	x0, 50 <pExportTableId>
    20:	580001c1 	ldr	x1, 58 <offset>
    24:	580001f0 	ldr	x16, 60 <_log_export>
    28:	d63f0200 	blr	x16
    2c:	a94107e0 	ldp	x0, x1, [sp, #16]
    30:	a9420fe2 	ldp	x2, x3, [sp, #32]
    34:	a94317e4 	ldp	x4, x5, [sp, #48]
    38:	a9441fe6 	ldp	x6, x7, [sp, #64]
    3c:	f9402be8 	ldr	x8, [sp, #80]
    40:	a8c67bfd 	ldp	x29, x30, [sp], #96
    44:	58000130 	ldr	x16, 68 <func>
    48:	d61f0200 	br	x16
    4c:	d503201f 	nop
  */
  struct {
    uint32_t insn[20];
    uint64_t literal[4];
  } code = {{0xa9ba7bfd, 0x910003fd, 0xa90107e0, 0xa9020fe2, 0xa90317e4, 0xa9041fe6, 0xf9002be8,
             0x580001a0, 0x580001c1, 0x580001f0, 0xd63f0200, 0xa94107e0, 0xa9420fe2, 0xa94317e4,
             0xa9441fe6, 0xf9402be8, 0xa8c67bfd, 0x58000130, 0xd61f0200, 0xd503201f},
            {(uint64_t)pExportTableId, offset, (uint64_t)&_log_export, (uint64_t)func}};

  _Static_assert(sizeof(code) <= WRAPPER_SIZE, "export wrapper too large");
  memcpy(pDest, &code, sizeof(code));
  *pDestTable = pDest;
}
#else
static void
_wrap_export(void *func, CUuuid *pExportTableId, size_t offset, void **pDestTable, void *pDest) {
  *pDestTable = func;
}
#endif

static const void *_wrap_export_table(const void *pExportTable, const CUuuid *pExportTableId) {
  size_t export_table_sz = *(size_t *)pExportTable;
  size_t num_entries = (export_table_sz - sizeof(size_t)) / sizeof(void *);
  size_t sz = WRAPPER_SIZE * num_entries + export_table_sz + sizeof(CUuuid);

  void *mem = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED)
    return pExportTable;

  char *puuid = (char *)mem + WRAPPER_SIZE * num_entries + export_table_sz;
  void **entries = (void **)((intptr_t)pExportTable + sizeof(size_t));
  size_t *newExportTable = (size_t *)((intptr_t)mem + WRAPPER_SIZE * num_entries);
  void **new_entries = (void **)((intptr_t)newExportTable + sizeof(size_t));

  *newExportTable = export_table_sz;
  memcpy(puuid, pExportTableId, sizeof(CUuuid));

  for (size_t i = 0; i < num_entries; i++) {
    if (entries[i]) {
      void *wrap;
      if ((wrap = cuda_extension_dispatcher(pExportTableId, sizeof(size_t) + i * sizeof(void *))))
        new_entries[i] = wrap;
      else
        _wrap_export(entries[i], (void *)puuid, sizeof(size_t) + i * sizeof(void *),
                     new_entries + i, (void **)((intptr_t)mem + i * WRAPPER_SIZE));
    } else
      new_entries[i] = entries[i];
  }

  __builtin___clear_cache((char *)mem, (char *)mem + WRAPPER_SIZE * num_entries);
  if (mprotect(mem, sz, PROT_READ | PROT_EXEC)) {
    munmap(mem, sz);
    return pExportTable;
  }
  return (void *)((intptr_t)mem + WRAPPER_SIZE * num_entries);
}

static const void *_wrap_buggy_export_table(const void *pExportTable,
                                            const CUuuid *pExportTableId) {
  size_t export_table_sz = 0;
  while (*(void **)((intptr_t)pExportTable + export_table_sz))
    export_table_sz += 8;

  size_t num_entries = (export_table_sz) / sizeof(void *);
  size_t sz = WRAPPER_SIZE * num_entries + export_table_sz + sizeof(CUuuid);

  void *mem = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED)
    return pExportTable;

  char *puuid = (char *)mem + WRAPPER_SIZE * num_entries + export_table_sz;
  void **entries = (void **)pExportTable;
  size_t *newExportTable = (size_t *)((intptr_t)mem + WRAPPER_SIZE * num_entries);
  void **new_entries = (void **)newExportTable;

  memcpy(puuid, pExportTableId, sizeof(CUuuid));

  for (size_t i = 0; i < num_entries; i++) {
    void *wrap;
    if ((wrap = cuda_extension_dispatcher(pExportTableId, i * sizeof(void *))))
      new_entries[i] = wrap;
    else
      _wrap_export(entries[i], (void *)puuid, i * sizeof(void *), new_entries + i,
                   (void **)((intptr_t)mem + i * WRAPPER_SIZE));
  }

  __builtin___clear_cache((char *)mem, (char *)mem + WRAPPER_SIZE * num_entries);
  if (mprotect(mem, sz, PROT_READ | PROT_EXEC)) {
    munmap(mem, sz);
    return pExportTable;
  }
  return (void *)((intptr_t)mem + WRAPPER_SIZE * num_entries);
}

static int _do_trace_export_tables = 0;
static pthread_mutex_t _cuda_export_tables_mutex = PTHREAD_MUTEX_INITIALIZER;

struct _export_table_h {
  CUuuid uuid;
  const void *export_table;
  UT_hash_handle hh;
};

static struct _export_table_h *_export_tables = NULL;

static const void *_wrap_and_cache_export_table(const void *pExportTable,
                                                const CUuuid *pExportTableId) {
  if (!pExportTable)
    return NULL;
  struct _export_table_h *export_table_h = NULL;
  pthread_mutex_lock(&_cuda_export_tables_mutex);
  HASH_FIND(hh, _export_tables, pExportTableId, sizeof(CUuuid), export_table_h);
  if (export_table_h) {
    pthread_mutex_unlock(&_cuda_export_tables_mutex);
    return export_table_h->export_table;
  }
  export_table_h = calloc(1, sizeof(struct _export_table_h));
  if (!export_table_h) {
    pthread_mutex_unlock(&_cuda_export_tables_mutex);
    return pExportTable;
  }
  export_table_h->uuid = *pExportTableId;
  if (*(size_t *)pExportTable < 0x1000)
    export_table_h->export_table = _wrap_export_table(pExportTable, pExportTableId);
  else
    export_table_h->export_table = _wrap_buggy_export_table(pExportTable, pExportTableId);
  HASH_ADD(hh, _export_tables, uuid, sizeof(CUuuid), export_table_h);
  pthread_mutex_unlock(&_cuda_export_tables_mutex);
  return export_table_h->export_table;
}

/* cudart checks the driver with a hash (cuexp_integrity_check) that covers the
   address of two export tables and of the check function. cudart sees our
   wrapped copies, the driver its originals, so we compute the hash again with
   the addresses cudart sees. Algorithm ported from ZLUDA (MIT/Apache-2.0),
   https://github.com/vosen/ZLUDA, dark_api/src/lib.rs. */
static const CUuuid _cudart_interface_uuid = {{0x6b, 0xd5, 0xfb, 0x6c, 0x5b, 0xf4, 0xe7, 0x4a, 0x89,
                                               0x87, 0xd9, 0x39, 0x12, 0xfd, 0x9d, 0xf9}};
static const CUuuid _integrity_check_uuid = {{0xd4, 0x08, 0x20, 0x55, 0xbd, 0xe6, 0x70, 0x4b, 0x8d,
                                              0x34, 0xba, 0x12, 0x3c, 0x66, 0xe1, 0xf2}};

static const uint8_t _integrity_mixing_table[256] = {
    0x29, 0x2E, 0x43, 0xC9, 0xA2, 0xD8, 0x7C, 0x01, 0x3D, 0x36, 0x54, 0xA1, 0xEC, 0xF0, 0x06, 0x13,
    0x62, 0xA7, 0x05, 0xF3, 0xC0, 0xC7, 0x73, 0x8C, 0x98, 0x93, 0x2B, 0xD9, 0xBC, 0x4C, 0x82, 0xCA,
    0x1E, 0x9B, 0x57, 0x3C, 0xFD, 0xD4, 0xE0, 0x16, 0x67, 0x42, 0x6F, 0x18, 0x8A, 0x17, 0xE5, 0x12,
    0xBE, 0x4E, 0xC4, 0xD6, 0xDA, 0x9E, 0xDE, 0x49, 0xA0, 0xFB, 0xF5, 0x8E, 0xBB, 0x2F, 0xEE, 0x7A,
    0xA9, 0x68, 0x79, 0x91, 0x15, 0xB2, 0x07, 0x3F, 0x94, 0xC2, 0x10, 0x89, 0x0B, 0x22, 0x5F, 0x21,
    0x80, 0x7F, 0x5D, 0x9A, 0x5A, 0x90, 0x32, 0x27, 0x35, 0x3E, 0xCC, 0xE7, 0xBF, 0xF7, 0x97, 0x03,
    0xFF, 0x19, 0x30, 0xB3, 0x48, 0xA5, 0xB5, 0xD1, 0xD7, 0x5E, 0x92, 0x2A, 0xAC, 0x56, 0xAA, 0xC6,
    0x4F, 0xB8, 0x38, 0xD2, 0x96, 0xA4, 0x7D, 0xB6, 0x76, 0xFC, 0x6B, 0xE2, 0x9C, 0x74, 0x04, 0xF1,
    0x45, 0x9D, 0x70, 0x59, 0x64, 0x71, 0x87, 0x20, 0x86, 0x5B, 0xCF, 0x65, 0xE6, 0x2D, 0xA8, 0x02,
    0x1B, 0x60, 0x25, 0xAD, 0xAE, 0xB0, 0xB9, 0xF6, 0x1C, 0x46, 0x61, 0x69, 0x34, 0x40, 0x7E, 0x0F,
    0x55, 0x47, 0xA3, 0x23, 0xDD, 0x51, 0xAF, 0x3A, 0xC3, 0x5C, 0xF9, 0xCE, 0xBA, 0xC5, 0xEA, 0x26,
    0x2C, 0x53, 0x0D, 0x6E, 0x85, 0x28, 0x84, 0x09, 0xD3, 0xDF, 0xCD, 0xF4, 0x41, 0x81, 0x4D, 0x52,
    0x6A, 0xDC, 0x37, 0xC8, 0x6C, 0xC1, 0xAB, 0xFA, 0x24, 0xE1, 0x7B, 0x08, 0x0C, 0xBD, 0xB1, 0x4A,
    0x78, 0x88, 0x95, 0x8B, 0xE3, 0x63, 0xE8, 0x6D, 0xE9, 0xCB, 0xD5, 0xFE, 0x3B, 0x00, 0x1D, 0x39,
    0xF2, 0xEF, 0xB7, 0x0E, 0x66, 0x58, 0xD0, 0xE4, 0xA6, 0x77, 0x72, 0xF8, 0xEB, 0x75, 0x4B, 0x0A,
    0x31, 0x44, 0x50, 0xB4, 0x8F, 0xED, 0x1F, 0x1A, 0xDB, 0x99, 0x8D, 0x33, 0x9F, 0x11, 0x83, 0x14};

static void _integrity_mix(uint8_t *acc, uint8_t value) {
  uint8_t i = acc[0x40];
  acc[i + 0x10] = value;
  acc[i + 0x20] = acc[i] ^ value;
  uint8_t t = _integrity_mixing_table[value ^ acc[0x41]] ^ acc[i + 0x30];
  acc[i + 0x30] = t;
  acc[0x41] = t;
  acc[0x40] = (i + 1) & 0xf;
  if (acc[0x40])
    return;
  t = 0x29;
  for (uint8_t round = 0; round < 0x12; round++) {
    if (round)
      t = _integrity_mixing_table[t];
    t ^= acc[0];
    acc[0] = t;
    for (int j = 1; j < 0x30; j++) {
      t = acc[j] ^ _integrity_mixing_table[t];
      acc[j] = t;
    }
    t += round;
  }
}

static void _integrity_mix_bytes(uint8_t *acc, const void *data, size_t size, uint8_t xor_mask) {
  for (size_t i = 0; i < size; i++)
    _integrity_mix(acc, ((const uint8_t *)data)[i] ^ xor_mask);
}

static void _integrity_finish(uint8_t *acc, uint64_t result[2]) {
  uint8_t pad = 16 - acc[0x40];
  for (uint8_t i = 0; i < pad; i++)
    _integrity_mix(acc, pad);
  for (int i = 0x30; i < 0x40; i++)
    _integrity_mix(acc, acc[i]);
  memcpy(result, acc, 16);
}

struct _integrity_input {
  uint32_t driver_version;
  uint32_t version;
  uint32_t process;
  uint32_t thread;
  const void *cudart_table;
  const void *integrity_check_table;
  const void *fn_address;
  uint64_t unix_seconds;
};

struct _integrity_device {
  CUuuid uuid;
  int pci_domain;
  int pci_bus;
  int pci_device;
};

static int _integrity_hash(const struct _integrity_input *in, uint64_t result[2]) {
  static const uint8_t seed[16] = {0x14, 0x6A, 0xDD, 0xAE, 0x53, 0xA9, 0xA7, 0x52,
                                   0xAA, 0x08, 0x41, 0x36, 0x0B, 0xF5, 0x5A, 0x9F};
  uint8_t acc[66] = {0};
  uint64_t inner[2];
  int count;
  if (CU_DEVICE_GET_COUNT_PTR(&count) != CUDA_SUCCESS)
    return 0;
  _integrity_mix_bytes(acc, seed, sizeof(seed), 0x36);
  _integrity_mix_bytes(acc, in, sizeof(*in), 0);
  for (int dev = 0; dev < count; dev++) {
    struct _integrity_device d;
    if (CU_DEVICE_GET_UUID_PTR(&d.uuid, dev) != CUDA_SUCCESS ||
        CU_DEVICE_GET_ATTRIBUTE_PTR(&d.pci_domain, CU_DEVICE_ATTRIBUTE_PCI_DOMAIN_ID, dev) !=
            CUDA_SUCCESS ||
        CU_DEVICE_GET_ATTRIBUTE_PTR(&d.pci_bus, CU_DEVICE_ATTRIBUTE_PCI_BUS_ID, dev) !=
            CUDA_SUCCESS ||
        CU_DEVICE_GET_ATTRIBUTE_PTR(&d.pci_device, CU_DEVICE_ATTRIBUTE_PCI_DEVICE_ID, dev) !=
            CUDA_SUCCESS)
      return 0;
    _integrity_mix_bytes(acc, &d, sizeof(d), 0);
  }
  _integrity_finish(acc, inner);
  memset(acc, 0, 16);
  memset(acc + 48, 0, 18);
  _integrity_mix_bytes(acc, seed, sizeof(seed), 0x5c);
  _integrity_mix_bytes(acc, inner, sizeof(inner), 0);
  _integrity_finish(acc, result);
  return 1;
}

static const void *_seen_export_table(const CUuuid *uuid, const void *original) {
  struct _export_table_h *export_table_h = NULL;
  pthread_mutex_lock(&_cuda_export_tables_mutex);
  HASH_FIND(hh, _export_tables, uuid, sizeof(CUuuid), export_table_h);
  pthread_mutex_unlock(&_cuda_export_tables_mutex);
  return export_table_h ? export_table_h->export_table : original;
}

static void _fix_integrity_check(unsigned int version,
                                 unsigned long long unixSeconds,
                                 cuexp_integrity_hash *pHash) {
  /* For versions ending in 0 or 1 the hash is a constant. */
  if (version % 10 < 2)
    return;
  const void *cudart_table, *integrity_table;
  int driver_version;
  if (CU_GET_EXPORT_TABLE_PTR(&cudart_table, &_cudart_interface_uuid) != CUDA_SUCCESS ||
      CU_GET_EXPORT_TABLE_PTR(&integrity_table, &_integrity_check_uuid) != CUDA_SUCCESS ||
      CU_DRIVER_GET_VERSION_PTR(&driver_version) != CUDA_SUCCESS)
    return;
  struct _integrity_input in = {.driver_version = driver_version,
                                .version = version,
                                .process = getpid(),
                                .thread = (uint32_t)pthread_self(),
                                .cudart_table = cudart_table,
                                .integrity_check_table = integrity_table,
                                .fn_address = ((void *const *)integrity_table)[1],
                                .unix_seconds = unixSeconds};
  uint64_t hash[2];
  /* Self-test: with the original addresses we must find the driver's hash. */
  if (!_integrity_hash(&in, hash) || memcmp(hash, pHash, sizeof(hash))) {
    fprintf(stderr,
            "THAPI: could not reproduce the CUDA integrity check hash (version %u), "
            "CUDA runtime calls can fail with 'integrity checks failed'\n",
            version);
    return;
  }
  in.cudart_table = _seen_export_table(&_cudart_interface_uuid, cudart_table);
  in.integrity_check_table = _seen_export_table(&_integrity_check_uuid, integrity_table);
  in.fn_address = ((void *const *)in.integrity_check_table)[1];
  if (_integrity_hash(&in, hash))
    memcpy(pHash, hash, sizeof(hash));
}

static inline void _dump_device_properties() {
  int count = 0;
  CUresult res;
  res = CU_DEVICE_GET_COUNT_PTR(&count);
  if (res != CUDA_SUCCESS)
    return;
  for (int ordinal = 0; ordinal < count; ordinal++) {
    CUdevice device;
    CUuuid uuid;
    char name[256];
    res = CU_DEVICE_GET_PTR(&device, ordinal);
    if (res != CUDA_SUCCESS)
      continue;
    res = CU_DEVICE_GET_NAME_PTR(name, 256, device);
    if (res != CUDA_SUCCESS)
      continue;
    res = CU_DEVICE_GET_UUID_PTR(&uuid, device);
    if (res != CUDA_SUCCESS)
      continue;
    do_tracepoint(lttng_ust_cuda_properties, device, ordinal, device, name, &uuid);
  }
}

static void _dump_properties() {
  if (tracepoint_enabled(lttng_ust_cuda_properties, device)) {
    _dump_device_properties();
  }
}

static inline void _dump_kernel_args(CUfunction f, void **kernelParams, void **extra) {
  (void)extra;
  size_t argCount;
  CUresult res;
  int count = 0;
  cuexp_function_arg_desc_query q;

  if (tracepoint_enabled(lttng_ust_cuda_args, arg_count)) {
    res = CUEXP_FUNCTION_GET_ARG_COUNT_PTR(f, &argCount);
    if (res != CUDA_SUCCESS)
      return;
    count = 1;
    do_tracepoint(lttng_ust_cuda_args, arg_count, f, argCount);
  }
  if (tracepoint_enabled(lttng_ust_cuda_args, arg_value)) {
    if (!count) {
      res = CUEXP_FUNCTION_GET_ARG_COUNT_PTR(f, &argCount);
      if (res != CUDA_SUCCESS)
        return;
    }
    if (kernelParams) {
      for (size_t i = 0; i < argCount; i++) {
        q.sz = 0x28;
        res = CUEXP_FUNCTION_GET_ARG_DESCRIPTOR_PTR(f, i, &q);
        if (res == CUDA_SUCCESS) {
          do_tracepoint(lttng_ust_cuda_args, arg_value, f, i, kernelParams[i], q.argSize);
        }
      }
    }
    if (extra) {
      void *argBuffer = NULL;
      size_t argBufferSize = 0;
      int indx = 0;
      while (extra[indx] != CU_LAUNCH_PARAM_END) {
        if ((void *)CU_LAUNCH_PARAM_BUFFER_POINTER == extra[indx]) {
          argBuffer = extra[indx + 1];
        } else if ((void *)CU_LAUNCH_PARAM_BUFFER_SIZE == extra[indx]) {
          argBufferSize = *(size_t *)(extra + indx + 1);
        }
        indx += 2;
      }
      if (argBuffer && argBufferSize) {
        for (size_t i = 0; i < argCount; i++) {
          q.sz = 0x28;
          res = CUEXP_FUNCTION_GET_ARG_DESCRIPTOR_PTR(f, i, &q);
          if (res == CUDA_SUCCESS && argBufferSize >= q.argOffset + q.argSize) {
            do_tracepoint(lttng_ust_cuda_args, arg_value, f, i,
                          (void *)((intptr_t)argBuffer + q.argOffset), q.argSize);
          }
        }
      }
    }
  }
}

static int _do_profile = 0;
static int _do_cleanup = 0;
static pthread_mutex_t _cuda_events_mutex = PTHREAD_MUTEX_INITIALIZER;

struct _cuda_event_s;
struct _cuda_event_s {
  struct _cuda_event_s *prev;
  struct _cuda_event_s *next;
  CUevent start;
  CUevent stop;
  CUcontext context;
};

struct _cuda_event_s *_events = NULL;

static inline void _register_cuda_event(CUevent hStart, CUevent hStop, CUcontext hContext) {
  struct _cuda_event_s *ev;

  ev = (struct _cuda_event_s *)calloc(1, sizeof(struct _cuda_event_s));
  if (!ev)
    goto error;

  ev->start = hStart;
  ev->stop = hStop;
  ev->context = hContext;
  tracepoint(lttng_ust_cuda_profiling, event_profiling, hStart, hStop);
  pthread_mutex_lock(&_cuda_events_mutex);
  DL_APPEND(_events, ev);
  pthread_mutex_unlock(&_cuda_events_mutex);
  return;
error:
  CU_EVENT_DESTROY_V2_PTR(hStart);
  CU_EVENT_DESTROY_V2_PTR(hStop);
}

static inline CUevent _create_record_event(CUstream hStream) {
  CUevent hEvent;
  CUcontext streamContext;
  CUcontext currentContext;
  if (hStream) {
    if (CU_CTX_GET_CURRENT_PTR(&currentContext) != CUDA_SUCCESS)
      return NULL;
    if (CU_STREAM_GET_CTX_PTR(hStream, &streamContext) != CUDA_SUCCESS)
      return NULL;
    if (streamContext != currentContext) {
      if (CU_CTX_PUSH_CURRENT_PTR(streamContext) != CUDA_SUCCESS)
        return NULL;
    }
  }
  if (CU_EVENT_CREATE_PTR(&hEvent, CU_EVENT_DEFAULT) != CUDA_SUCCESS) {
    hEvent = NULL;
  } else {
    if (CU_EVENT_RECORD_PTR(hEvent, hStream) != CUDA_SUCCESS) {
      CU_EVENT_DESTROY_V2_PTR(hEvent);
      hEvent = NULL;
    }
  }
  if (hStream && streamContext != currentContext) {
    CU_CTX_POP_CURRENT_PTR(&streamContext);
  }
  return hEvent;
}

static inline void _event_profile(CUresult status, CUevent hStart, CUstream hStream) {
  CUevent hStop;
  CUcontext hContext;
  if (status != CUDA_SUCCESS) {
    CU_EVENT_DESTROY_V2_PTR(hStart);
    return;
  }
  if (hStart) {
    hStop = _create_record_event(hStream);
    if (!hStop) {
      CU_EVENT_DESTROY_V2_PTR(hStart);
      return;
    }
    if (hStream)
      CU_STREAM_GET_CTX_PTR(hStream, &hContext);
    else
      CU_CTX_GET_CURRENT_PTR(&hContext);
    _register_cuda_event(hStart, hStop, hContext);
  }
}

static void _profile_event_results(struct _cuda_event_s *ev) {
  float milliseconds;
  CUresult startStatus, stopStatus, status;

  if (tracepoint_enabled(lttng_ust_cuda_profiling, event_profiling_results)) {
    startStatus = CU_EVENT_QUERY_PTR(ev->start);
    stopStatus = CU_EVENT_QUERY_PTR(ev->stop);
    status = CU_EVENT_ELAPSED_TIME_PTR(&milliseconds, ev->start, ev->stop);
    do_tracepoint(lttng_ust_cuda_profiling, event_profiling_results, ev->start, ev->stop,
                  startStatus, stopStatus, status, milliseconds);
  }
}

static void _context_event_cleanup(CUcontext hContext) {
  struct _cuda_event_s *ev, *tmp;
  struct _cuda_event_s *evs = NULL;

  pthread_mutex_lock(&_cuda_events_mutex);
  DL_FOREACH_SAFE (_events, ev, tmp) {
    if (ev->context == hContext) {
      DL_DELETE(_events, ev);
      DL_APPEND(evs, ev);
    }
  }
  pthread_mutex_unlock(&_cuda_events_mutex);

  DL_FOREACH_SAFE (evs, ev, tmp) {
    DL_DELETE(evs, ev);
    _profile_event_results(ev);
    CU_EVENT_DESTROY_V2_PTR(ev->start);
    CU_EVENT_DESTROY_V2_PTR(ev->stop);
    free(ev);
  }
}

static void _event_cleanup() {
  struct _cuda_event_s *ev, *tmp;
  DL_FOREACH_SAFE (_events, ev, tmp) {
    DL_DELETE(_events, ev);
    _profile_event_results(ev);
    CU_EVENT_DESTROY_V2_PTR(ev->start);
    CU_EVENT_DESTROY_V2_PTR(ev->stop);
    free(ev);
  }
}

static pthread_mutex_t _primary_contexts_mutex = PTHREAD_MUTEX_INITIALIZER;

struct _primary_contexts_s {
  CUdevice dev;
  UT_hash_handle hh;
  CUcontext ctx;
  unsigned int refcount;
};

struct _primary_contexts_s *_primary_contexts = NULL;

static inline void _primary_context_retain(CUdevice dev, CUcontext ctx) {
  struct _primary_contexts_s *p_c = NULL;

  pthread_mutex_lock(&_primary_contexts_mutex);
  HASH_FIND_INT(_primary_contexts, &dev, p_c);
  if (p_c != NULL && ctx == p_c->ctx) {
    p_c->refcount++;
  } else {
    p_c = (struct _primary_contexts_s *)calloc(1, sizeof(struct _primary_contexts_s));
    p_c->dev = dev;
    p_c->ctx = ctx;
    p_c->refcount = 1;
    HASH_ADD_INT(_primary_contexts, dev, p_c);
  }
  pthread_mutex_unlock(&_primary_contexts_mutex);
}

static inline void _primary_context_release(CUdevice dev) {
  struct _primary_contexts_s *p_c = NULL;

  pthread_mutex_lock(&_primary_contexts_mutex);
  HASH_FIND_INT(_primary_contexts, &dev, p_c);
  if (p_c != NULL) {
    p_c->refcount--;
    if (0 == p_c->refcount) {
      HASH_DEL(_primary_contexts, p_c);
      _context_event_cleanup(p_c->ctx);
      pthread_mutex_unlock(&_primary_contexts_mutex);
      free(p_c);
    } else
      pthread_mutex_unlock(&_primary_contexts_mutex);
  } else
    pthread_mutex_unlock(&_primary_contexts_mutex);
}

static inline void _primary_context_reset(CUdevice dev) {
  struct _primary_contexts_s *p_c = NULL;

  pthread_mutex_lock(&_primary_contexts_mutex);
  HASH_FIND_INT(_primary_contexts, &dev, p_c);
  if (p_c != NULL) {
    _context_event_cleanup(p_c->ctx);
  }
  pthread_mutex_unlock(&_primary_contexts_mutex);
}

static void THAPI_ATTRIBUTE_DESTRUCTOR _lib_cleanup() {
  if (_do_cleanup) {
    if (_do_profile) {
      _event_cleanup();
    }
  }
}

static void _load_tracer(void) {
  char *s = NULL;
  void *handle = NULL;
  int verbose = 0;

  handle =
      thapi_dlopen_real("LTTNG_UST_CUDA_LIBCUDA", "libcuda.so",
                        RTLD_LAZY | RTLD_LOCAL | RTLD_DEEPBIND, "cuInit", (void *)&cuInit, "cuda");

  s = getenv("LTTNG_UST_CUDA_VERBOSE");
  if (s)
    verbose = 1;

  find_cuda_symbols(handle, verbose);
  find_cuda_extensions();

  s = getenv("LTTNG_UST_CUDA_PROFILE");
  if (s)
    _do_profile = 1;
  if (tracepoint_enabled(lttng_ust_cuda_exports, export_called))
    _do_trace_export_tables = 1;

  _do_cleanup = 1;
#ifndef THAPI_USE_DESTRUCTORS
  CU_INIT_PTR(0);
  atexit(_lib_cleanup);
#endif
}

THAPI_INIT_ONCE(_init_tracer, _load_tracer)

static void _load_cuda(void) { _dump_properties(); }

THAPI_INIT_ONCE(_init_cuda, _load_cuda)
