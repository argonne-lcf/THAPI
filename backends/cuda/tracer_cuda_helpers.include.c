#include "tracer_init_utils.h"
#include <stddef.h>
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

static const void *
_wrap_sized_table(const void *pExportTable, size_t export_table_sz, const CUuuid *pExportTableId) {
  size_t num_entries = (export_table_sz - sizeof(size_t)) / sizeof(void *);
  size_t sz = WRAPPER_SIZE * num_entries + export_table_sz + sizeof(CUuuid);

  void *mem = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED)
    return pExportTable;

  char *puuid = (char *)mem + WRAPPER_SIZE * num_entries + export_table_sz;
  void **entries = (void **)((intptr_t)pExportTable + sizeof(size_t));
  size_t *newExportTable = (size_t *)((intptr_t)mem + WRAPPER_SIZE * num_entries);
  void **new_entries = (void **)((intptr_t)newExportTable + sizeof(size_t));

  *newExportTable = *(size_t *)pExportTable;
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

static const void *_wrap_export_table(const void *pExportTable, const CUuuid *pExportTableId) {
  return _wrap_sized_table(pExportTable, *(size_t *)pExportTable, pExportTableId);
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

/* cuexp_tools_interface_of_kind (41ae717d+0x8) hands CUPTI and perfworks a
   table that cuGetExportTable never returns: its first word is the size (low
   32 bits) and a version (high 32 bits). Wrap it like an export table, under
   a made-up id: 41ae717d, then "kind", then the kind. */
static const void *_wrap_tools_interface(const void *table, int kind) {
  static const void *wrapped[8];
  static CUuuid ids[8];
  if (kind < 0 || kind >= 8)
    return table;
  pthread_mutex_lock(&_cuda_export_tables_mutex);
  if (!wrapped[kind]) {
    CUuuid id = {{0x41, 0xae, 0x71, 0x7d, 'k', 'i', 'n', 'd', 0, 0, 0, 0, 0, 0, 0, (char)kind}};
    ids[kind] = id;
    wrapped[kind] = _wrap_sized_table(table, *(const uint32_t *)table, &ids[kind]);
  }
  pthread_mutex_unlock(&_cuda_export_tables_mutex);
  return wrapped[kind];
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

/* Kernel times from CUPTI kernel records, measured by the GPU itself (HES)
   on Blackwell and later; on older GPUs CUPTI instruments the kernels. CUPTI
   is dlopen'ed, never linked. We use our own CUPTI 13 subscriber. CUPTI calls us back
   inside each launch with the correlation id of its kernel record; we trace
   the id at launch and the kernel records, and the babeltrace plugin joins
   them.
   Once a CUPTI 13 subscriber exists, CUPTI refuses the older
   single-subscriber calls, so we also define those and run them on a
   subscriber of the application's own (see "Application CUPTI calls"). */
#define _CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL 10
#define _CUPTI_ACTIVITY_ATTR_ZEROED_OUT_ACTIVITY_BUFFER 5
#define _CUPTI_ACTIVITY_KIND_DEVICE 8
#define _CUPTI_ACTIVITY_KIND_CONTEXT 9
#define _CUPTI_ACTIVITY_ATTR_ENABLE_HES 13
#define _CUPTI_ACTIVITY_ATTR_ENABLE_KERNEL_LATENCY_TIMESTAMPS 15
#define _CUPTI_ACTIVITY_ATTR_ENABLE_ALL_SYNC_RECORDS 16
#define _CUPTI_ACTIVITY_ATTR_ENABLE_CUDA_EVENT_DEVICE_TIMESTAMPS 17
#define _CUPTI_ACTIVITY_ATTR_ENABLE_DEVICE_GRAPH_TRACE 19
#define _CUPTI_CB_DOMAIN_DRIVER_API 1
#define _CUPTI_CB_DOMAIN_STATE 6
#define _CUPTI_API_ENTER 0
#define _CUPTI_CBID_STATE_FATAL_ERROR 1
#define _CUPTI_CBID_STATE_ERROR 2

struct _cupti_activity {
  uint32_t kind;
};

/* Start of CUpti_ActivityKernel4 to CUpti_ActivityKernel11 (CUDA 9 to 13) */
struct _cupti_kernel {
  uint32_t kind;
  uint32_t unused0[3];
  uint64_t start;
  uint64_t end;
  uint64_t completed;
  uint32_t deviceId;
  uint32_t contextId;
  uint32_t streamId;
  uint32_t unused1[10];
  uint32_t correlationId;
  int64_t gridId;
};
_Static_assert(offsetof(struct _cupti_kernel, start) == 16, "CUpti_ActivityKernel layout");
_Static_assert(offsetof(struct _cupti_kernel, correlationId) == 92, "CUpti_ActivityKernel layout");
_Static_assert(offsetof(struct _cupti_kernel, gridId) == 96, "CUpti_ActivityKernel layout");

/* Start of CUpti_CallbackData */
struct _cupti_callback_data {
  uint32_t callbackSite;
  uint32_t unused0[15];
  uint32_t correlationId;
};
_Static_assert(offsetof(struct _cupti_callback_data, correlationId) == 64,
               "CUpti_CallbackData layout");

/* CUpti_SubscriberParams */
struct _cupti_subscriber_params {
  size_t structSize;
  const char *subscriberName;
  char *oldSubscriberName;
  size_t oldSubscriberSize;
  uint8_t allowMultipleSubscribers;
  uint8_t padding[7];
};
_Static_assert(sizeof(struct _cupti_subscriber_params) == 40, "CUpti_SubscriberParams layout");

static int _do_hw_profile = 0;
static __thread uint32_t _hw_correlation;
static void *_cupti_handle;
static void *_cupti_subscriber;
static int (*_cupti_get_next_record)(void *subscriber,
                                     uint8_t *buffer,
                                     size_t size,
                                     struct _cupti_activity **r);
static int (*_cupti_flush_all)(uint32_t flag);
static int (*_cupti_disable)(void *subscriber, int kind, void *config);

static inline void _hw_profile_start(void) { _hw_correlation = 0; }

static inline void _hw_profile_stop(CUresult status) {
  if (status == CUDA_SUCCESS && _hw_correlation)
    tracepoint(lttng_ust_cuda_profiling, hw_kernel_launch, _hw_correlation);
}

/* CUPTI asks for buffers inside kernel launches. Hand it small zeroed
   buffers, touched before and reused, so neither page faults (~270 us for
   1 MB) nor CUPTI zeroing them land in the launch. Reused buffers are zeroed
   again on CUPTI's thread, once their records are read. */
#define _CUPTI_BUFFER_SIZE (64 * 1024)
static uint8_t *_cupti_buffers[64];
static int _cupti_buffer_count;
static pthread_mutex_t _cupti_buffer_mutex = PTHREAD_MUTEX_INITIALIZER;

static uint8_t *_cupti_buffer_new(void) {
  uint8_t *b = (uint8_t *)aligned_alloc(8, _CUPTI_BUFFER_SIZE);
  if (b)
    memset(b, 0, _CUPTI_BUFFER_SIZE);
  return b;
}

static void _cupti_buffer_put(uint8_t *b) {
  pthread_mutex_lock(&_cupti_buffer_mutex);
  if (b && _cupti_buffer_count < (int)(sizeof(_cupti_buffers) / sizeof(_cupti_buffers[0]))) {
    _cupti_buffers[_cupti_buffer_count++] = b;
    b = NULL;
  }
  pthread_mutex_unlock(&_cupti_buffer_mutex);
  free(b);
}

static void
_cupti_buffer_requested(uint8_t **buffer, size_t *size, size_t *maxNumRecords, void *info) {
  (void)info;
  uint8_t *b = NULL;
  pthread_mutex_lock(&_cupti_buffer_mutex);
  if (_cupti_buffer_count)
    b = _cupti_buffers[--_cupti_buffer_count];
  pthread_mutex_unlock(&_cupti_buffer_mutex);
  *buffer = b ? b : _cupti_buffer_new();
  *size = _CUPTI_BUFFER_SIZE;
  *maxNumRecords = 0;
}

static void _cupti_buffer_completed(uint8_t *buffer, size_t size, size_t validSize, void *info) {
  (void)size;
  (void)info;
  struct _cupti_activity *r = NULL;
  while (_cupti_get_next_record(_cupti_subscriber, buffer, validSize, &r) == 0) {
    if (r->kind == _CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL) {
      struct _cupti_kernel *k = (struct _cupti_kernel *)r;
      tracepoint(lttng_ust_cuda_profiling, hw_kernel_times, k->correlationId, k->deviceId,
                 k->streamId, k->gridId, k->start, k->end);
    }
  }
  memset(buffer, 0, validSize);
  _cupti_buffer_put(buffer);
}

/* Inside a launch: the correlation id of its kernel record. CUPTI also
   reports through its state callbacks when it cannot keep the hardware
   path; stop asking for kernel records then. */
static void _cupti_callback(void *userdata, int domain, uint32_t cbid, const void *data) {
  (void)userdata;
  if (domain == _CUPTI_CB_DOMAIN_DRIVER_API) {
    const struct _cupti_callback_data *d = (const struct _cupti_callback_data *)data;
    if (d->callbackSite == _CUPTI_API_ENTER)
      _hw_correlation = d->correlationId;
  } else if (domain == _CUPTI_CB_DOMAIN_STATE &&
             (cbid == _CUPTI_CBID_STATE_ERROR || cbid == _CUPTI_CBID_STATE_FATAL_ERROR)) {
    _do_hw_profile = 0;
    _cupti_disable(_cupti_subscriber, _CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL, NULL);
  }
}

static void _hw_profile_flush(void) {
  if (_do_hw_profile)
    _cupti_flush_all(1);
}

static int _has_hes_device(void) {
  int count, major;
  if (CU_DEVICE_GET_COUNT_PTR(&count) != CUDA_SUCCESS)
    return 0;
  for (int dev = 0; dev < count; dev++)
    if (CU_DEVICE_GET_ATTRIBUTE_PTR(&major, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR, dev) ==
            CUDA_SUCCESS &&
        major >= 10)
      return 1;
  return 0;
}

/* A CUPTI with CUPTI 13 subscribers at path, or NULL. CUPTI loads
   libnvperf_host.so by name: load it first from the same directory. */
static void *_dlopen_cupti_at(const char *path) {
  const char *slash = strrchr(path, '/');
  if (slash) {
    char nvperf[4096];
    if (snprintf(nvperf, sizeof(nvperf), "%.*s/libnvperf_host.so", (int)(slash - path), path) <
        (int)sizeof(nvperf))
      dlopen(nvperf, RTLD_LAZY | RTLD_LOCAL);
  }
  void *h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
  if (h && !dlsym(h, "cuptiSubscribe_v2")) {
    dlclose(h);
    h = NULL;
  }
  return h;
}

/* The application's CUPTI if it has one, so that we share it; else the
   first CUPTI 13 we find. */
static int _cupti_global;
static void *_dlopen_cupti(void) {
  /* We define none of the names we look up, so they come from its CUPTI */
  if (dlsym(RTLD_DEFAULT, "cuptiGetVersion")) {
    if (!dlsym(RTLD_DEFAULT, "cuptiSubscribe_v2"))
      return NULL;
    _cupti_global = 1;
    return dlopen(NULL, RTLD_LAZY);
  }
  char path[4096];
  void *h = NULL;
  const char *e = getenv("LTTNG_UST_CUDA_LIBCUPTI");
  if (e)
    h = _dlopen_cupti_at(e);
  if (!h)
    h = _dlopen_cupti_at("libcupti.so.13");
  const char *roots[] = {getenv("CUDA_HOME"), getenv("CUDA_PATH"), "/usr/local/cuda"};
  for (size_t i = 0; !h && i < sizeof(roots) / sizeof(roots[0]); i++)
    if (roots[i] && snprintf(path, sizeof(path), "%s/extras/CUPTI/lib64/libcupti.so.13", roots[i]) <
                        (int)sizeof(path))
      h = _dlopen_cupti_at(path);
  if (!h)
    h = _dlopen_cupti_at("libcupti.so");
  return h;
}

static void _cupti_redirect_all(void);

/* Why we keep the cudaEvent pair, with LTTNG_UST_CUDA_VERBOSE */
static void _hw_profile_fallback(const char *why, int r) {
  if (getenv("LTTNG_UST_CUDA_VERBOSE"))
    fprintf(stderr, "THAPI: CUDA kernel times from cudaEvents: %s (%d)\n", why, r);
}

/* After cuInit, before the application uses CUPTI: HES must be on before
   any subscriber enables an activity. GPUs without HES refuse it. */
static void _hw_profile_init(void) {
  const char *s = getenv("LTTNG_UST_CUDA_PROFILE_HW");
  if (s && !strcmp(s, "0"))
    return;
  void *h = _dlopen_cupti();
  if (!h)
    return _hw_profile_fallback("no CUPTI 13 or later", 0);
  int (*subscribe)(void **, void *, void *, struct _cupti_subscriber_params *) =
      dlsym(h, "cuptiSubscribe_v2");
  int (*enable_domain)(uint32_t, void *, int) = dlsym(h, "cuptiEnableDomain");
  int (*set_attribute)(void *, int, size_t *, void *) = dlsym(h, "cuptiActivitySetAttribute_v2");
  int (*get_attribute)(void *, int, size_t *, void *) = dlsym(h, "cuptiActivityGetAttribute_v2");
  int (*register_callbacks)(void *, void *, void *) = dlsym(h, "cuptiActivityRegisterCallbacks_v2");
  int (*enable)(void *, int, void *) = dlsym(h, "cuptiActivityEnable_v2");
  int (*enable_and_dump)(void *, int, void *) = dlsym(h, "cuptiActivityEnableAndDump_v2");
  int (*enable_callback)(uint32_t, void *, int, uint32_t) = dlsym(h, "cuptiEnableCallback");
  _cupti_get_next_record = dlsym(h, "cuptiActivityGetNextRecord_v2");
  _cupti_flush_all = dlsym(h, "cuptiActivityFlushAll");
  _cupti_disable = dlsym(h, "cuptiActivityDisable_v2");
  if (!subscribe || !enable_domain || !set_attribute || !get_attribute || !register_callbacks ||
      !enable || !enable_callback || !_cupti_get_next_record || !_cupti_flush_all ||
      !_cupti_disable)
    return _hw_profile_fallback("CUPTI misses a function", 0);
  struct _cupti_subscriber_params params = {
      .structSize = sizeof(params), .subscriberName = "THAPI", .allowMultipleSubscribers = 1};
  int r = subscribe(&_cupti_subscriber, (void *)_cupti_callback, NULL, &params);
  if (r) {
    _cupti_subscriber = NULL;
    return _hw_profile_fallback("cuptiSubscribe_v2", r);
  }
  _cupti_handle = h;
  if ((r = enable_domain(1, _cupti_subscriber, _CUPTI_CB_DOMAIN_STATE))) {
    _hw_profile_fallback("cuptiEnableDomain", r);
    goto redirect;
  }
  uint8_t hes = 1;
  size_t hes_size = sizeof(hes);
  if (_has_hes_device())
    set_attribute(_cupti_subscriber, _CUPTI_ACTIVITY_ATTR_ENABLE_HES, &hes_size, &hes);
  if ((get_attribute(_cupti_subscriber, _CUPTI_ACTIVITY_ATTR_ENABLE_HES, &hes_size, &hes) ||
       !hes) &&
      getenv("LTTNG_UST_CUDA_VERBOSE"))
    fprintf(stderr, "THAPI: CUDA kernel times from CUPTI, without hardware events\n");
  /* Called back inside these only */
  static const uint32_t launches[] = {307 /* cuLaunchKernel */,
                                      442 /* cuLaunchKernel_ptsz */,
                                      652 /* cuLaunchKernelEx */,
                                      653 /* cuLaunchKernelEx_ptsz */,
                                      477 /* cuLaunchCooperativeKernel */,
                                      478 /* cuLaunchCooperativeKernel_ptsz */,
                                      115 /* cuLaunch */,
                                      116 /* cuLaunchGrid */,
                                      117 /* cuLaunchGridAsync */};
  uint8_t zeroed = 1;
  size_t zeroed_size = sizeof(zeroed);
  set_attribute(_cupti_subscriber, _CUPTI_ACTIVITY_ATTR_ZEROED_OUT_ACTIVITY_BUFFER, &zeroed_size,
                &zeroed);
  for (int i = 0; i < 4; i++)
    _cupti_buffer_put(_cupti_buffer_new());
  if ((r = register_callbacks(_cupti_subscriber, (void *)_cupti_buffer_requested,
                              (void *)_cupti_buffer_completed))) {
    _hw_profile_fallback("cuptiActivityRegisterCallbacks_v2", r);
    goto redirect;
  }
  for (size_t i = 0; i < sizeof(launches) / sizeof(launches[0]); i++)
    if ((r = enable_callback(1, _cupti_subscriber, _CUPTI_CB_DOMAIN_DRIVER_API, launches[i]))) {
      _hw_profile_fallback("launch callbacks", r);
      goto redirect;
    }
  if ((r = enable(_cupti_subscriber, _CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL, NULL))) {
    _hw_profile_fallback("kernel records", r);
    goto redirect;
  }
  /* Records written now: CUPTI sets up this thread's buffer here, not in
     the first launch. We ignore them. */
  if (enable_and_dump) {
    enable_and_dump(_cupti_subscriber, _CUPTI_ACTIVITY_KIND_DEVICE, NULL);
    enable_and_dump(_cupti_subscriber, _CUPTI_ACTIVITY_KIND_CONTEXT, NULL);
  }
  /* After CUPTI's own exit handlers were registered, so it runs before them */
  atexit(_hw_profile_flush);
  _do_hw_profile = 1;
redirect:
  /* Last: CUPTI calls some of the older entry points from inside itself */
  _cupti_redirect_all();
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

static void _load_cuda(void) {
  _dump_properties();
  if (_do_profile)
    _hw_profile_init();
}

THAPI_INIT_ONCE(_init_cuda, _load_cuda)

/* Application CUPTI calls. Once our subscriber exists, CUPTI refuses the
   older single-subscriber calls, so we run them on a CUPTI 13 subscriber of
   the application's own. We define them, which catches applications linked
   with CUPTI, and their first call brings our subscriber up first, so it
   never matters which side calls CUPTI first. Once we are subscribed, the
   CUPTI entry points jump to ours, which catches dlsym(handle) too. The
   application keeps its records; when it asks for HES, it shares ours;
   cuptiFinalize only drops its own subscriber. */
#define _CUPTI_ERROR_NOT_COMPATIBLE 14
static void *_cupti_app_subscriber;
static pthread_mutex_t _cupti_app_mutex = PTHREAD_MUTEX_INITIALIZER;
static void (*_cupti_app_requested)(uint8_t **, size_t *, size_t *);
static void (*_cupti_app_completed)(void *, uint32_t, uint8_t *, size_t, size_t);
static int _cupti_redirected;

#define _CUPTI_SYM(var, handle, name)                                                              \
  static void *var;                                                                                \
  if (!var)                                                                                        \
  var = dlsym(handle, name)

/* The original, while CUPTI entry points are not redirected to ours */
#define _CUPTI_REAL(name, type, args)                                                              \
  do {                                                                                             \
    if (_cupti_redirected)                                                                         \
      return _CUPTI_ERROR_NOT_COMPATIBLE;                                                          \
    _CUPTI_SYM(real, RTLD_NEXT, #name);                                                            \
    return ((type)real)args;                                                                       \
  } while (0)

/* CUPTI calling one of these from inside itself, while we forward it, would
   loop: answer what CUPTI would answer then */
#define _CUPTI_FORWARD(call)                                                                       \
  do {                                                                                             \
    static __thread int busy;                                                                      \
    if (busy)                                                                                      \
      return _CUPTI_ERROR_NOT_COMPATIBLE;                                                          \
    busy = 1;                                                                                      \
    int r_ = (call);                                                                               \
    busy = 0;                                                                                      \
    return r_;                                                                                     \
  } while (0)

static int _cupti_shared(void) {
  _init_tracer();
  _init_cuda();
  return _cupti_subscriber != NULL;
}

static void *_cupti_app(void) {
  if (!_cupti_shared())
    return NULL;
  void *app = __atomic_load_n(&_cupti_app_subscriber, __ATOMIC_ACQUIRE);
  if (app)
    return app;
  pthread_mutex_lock(&_cupti_app_mutex);
  if (!_cupti_app_subscriber) {
    _CUPTI_SYM(subscribe, _cupti_handle, "cuptiSubscribe_v2");
    struct _cupti_subscriber_params params = {.structSize = sizeof(params),
                                              .subscriberName = "application",
                                              .allowMultipleSubscribers = 1};
    if (((int (*)(void **, void *, void *, struct _cupti_subscriber_params *))subscribe)(
            &app, NULL, NULL, &params) == 0)
      __atomic_store_n(&_cupti_app_subscriber, app, __ATOMIC_RELEASE);
  }
  app = _cupti_app_subscriber;
  pthread_mutex_unlock(&_cupti_app_mutex);
  return app;
}

static void _cupti_app_buffer_requested(uint8_t **buffer, size_t *size, size_t *max, void *info) {
  (void)info;
  _cupti_app_requested(buffer, size, max);
}

static void _cupti_app_buffer_completed(uint8_t *buffer, size_t size, size_t valid, void *info) {
  (void)info;
  _cupti_app_completed(NULL, 0, buffer, size, valid);
}

int cuptiActivityRegisterCallbacks(void *requested, void *completed) {
  void *app = _cupti_app();
  if (app) {
    _cupti_app_requested = (void (*)(uint8_t **, size_t *, size_t *))requested;
    _cupti_app_completed = (void (*)(void *, uint32_t, uint8_t *, size_t, size_t))completed;
    _CUPTI_SYM(v2, _cupti_handle, "cuptiActivityRegisterCallbacks_v2");
    _CUPTI_FORWARD(((int (*)(void *, void *, void *))v2)(app, (void *)_cupti_app_buffer_requested,
                                                         (void *)_cupti_app_buffer_completed));
  }
  _CUPTI_REAL(cuptiActivityRegisterCallbacks, int (*)(void *, void *), (requested, completed));
}

/* name(int kind) -> name_v2(subscriber, kind, NULL) */
#define _CUPTI_APP_KIND(name)                                                                      \
  int name(int kind) {                                                                             \
    void *app = _cupti_app();                                                                      \
    if (app) {                                                                                     \
      _CUPTI_SYM(v2, _cupti_handle, #name "_v2");                                                  \
      _CUPTI_FORWARD(((int (*)(void *, int, void *))v2)(app, kind, NULL));                         \
    }                                                                                              \
    _CUPTI_REAL(name, int (*)(int), (kind));                                                       \
  }

_CUPTI_APP_KIND(cuptiActivityEnable)
_CUPTI_APP_KIND(cuptiActivityDisable)
_CUPTI_APP_KIND(cuptiActivityEnableAndDump)

int cuptiActivityGetNextRecord(uint8_t *buffer, size_t valid, void **record) {
  void *app = _cupti_app();
  if (app) {
    _CUPTI_SYM(v2, _cupti_handle, "cuptiActivityGetNextRecord_v2");
    _CUPTI_FORWARD(((int (*)(void *, uint8_t *, size_t, void **))v2)(app, buffer, valid, record));
  }
  _CUPTI_REAL(cuptiActivityGetNextRecord, int (*)(uint8_t *, size_t, void **),
              (buffer, valid, record));
}

/* name(int attr, size_t *size, void *value) -> name_v2(subscriber, ...) */
#define _CUPTI_APP_ATTR(name)                                                                      \
  int name(int attr, size_t *size, void *value) {                                                  \
    void *app = _cupti_app();                                                                      \
    if (app) {                                                                                     \
      _CUPTI_SYM(v2, _cupti_handle, #name "_v2");                                                  \
      _CUPTI_FORWARD(((int (*)(void *, int, size_t *, void *))v2)(app, attr, size, value));        \
    }                                                                                              \
    _CUPTI_REAL(name, int (*)(int, size_t *, void *), (attr, size, value));                        \
  }

_CUPTI_APP_ATTR(cuptiActivityGetAttribute)
_CUPTI_APP_ATTR(cuptiActivitySetAttribute)

int cuptiActivityPushExternalCorrelationId(int kind, uint64_t id) {
  void *app = _cupti_app();
  if (app) {
    _CUPTI_SYM(v2, _cupti_handle, "cuptiActivityPushExternalCorrelationId_v2");
    _CUPTI_FORWARD(((int (*)(void *, int, uint64_t))v2)(app, kind, id));
  }
  _CUPTI_REAL(cuptiActivityPushExternalCorrelationId, int (*)(int, uint64_t), (kind, id));
}

int cuptiActivityPopExternalCorrelationId(int kind, uint64_t *id) {
  void *app = _cupti_app();
  if (app) {
    _CUPTI_SYM(v2, _cupti_handle, "cuptiActivityPopExternalCorrelationId_v2");
    _CUPTI_FORWARD(((int (*)(void *, int, uint64_t *))v2)(app, kind, id));
  }
  _CUPTI_REAL(cuptiActivityPopExternalCorrelationId, int (*)(int, uint64_t *), (kind, id));
}

/* name(uint32_t cbid, uint8_t enable) -> name_v2(subscriber, cbid, enable) */
#define _CUPTI_APP_API(name)                                                                       \
  int name(uint32_t cbid, uint8_t enable) {                                                        \
    void *app = _cupti_app();                                                                      \
    if (app) {                                                                                     \
      _CUPTI_SYM(v2, _cupti_handle, #name "_v2");                                                  \
      _CUPTI_FORWARD(((int (*)(void *, uint32_t, uint8_t))v2)(app, cbid, enable));                 \
    }                                                                                              \
    _CUPTI_REAL(name, int (*)(uint32_t, uint8_t), (cbid, enable));                                 \
  }

_CUPTI_APP_API(cuptiActivityEnableDriverApi)
_CUPTI_APP_API(cuptiActivityEnableRuntimeApi)

/* Older switches that are attributes for CUPTI 13 subscribers. A switch that
   is shared and already where the application wants it is a success. */
static int _cupti_app_flag(void *app, int attr, uint8_t want) {
  _CUPTI_SYM(set, _cupti_handle, "cuptiActivitySetAttribute_v2");
  _CUPTI_SYM(get, _cupti_handle, "cuptiActivityGetAttribute_v2");
  size_t size = sizeof(want);
  uint8_t have = !want;
  int r = ((int (*)(void *, int, size_t *, void *))set)(app, attr, &size, &want);
  if (r != 0 && ((int (*)(void *, int, size_t *, void *))get)(app, attr, &size, &have) == 0 &&
      have == want)
    return 0;
  return r;
}

#define _CUPTI_APP_FLAG(name, attr)                                                                \
  int name(uint8_t enable) {                                                                       \
    void *app = _cupti_app();                                                                      \
    if (app)                                                                                       \
      _CUPTI_FORWARD(_cupti_app_flag(app, attr, enable));                                          \
    _CUPTI_REAL(name, int (*)(uint8_t), (enable));                                                 \
  }

_CUPTI_APP_FLAG(cuptiActivityEnableHWTrace, _CUPTI_ACTIVITY_ATTR_ENABLE_HES)
_CUPTI_APP_FLAG(cuptiActivityEnableLatencyTimestamps,
                _CUPTI_ACTIVITY_ATTR_ENABLE_KERNEL_LATENCY_TIMESTAMPS)
_CUPTI_APP_FLAG(cuptiActivityEnableAllSyncRecords, _CUPTI_ACTIVITY_ATTR_ENABLE_ALL_SYNC_RECORDS)
_CUPTI_APP_FLAG(cuptiActivityEnableCudaEventDeviceTimestamps,
                _CUPTI_ACTIVITY_ATTR_ENABLE_CUDA_EVENT_DEVICE_TIMESTAMPS)
_CUPTI_APP_FLAG(cuptiActivityEnableDeviceGraph, _CUPTI_ACTIVITY_ATTR_ENABLE_DEVICE_GRAPH_TRACE)

/* The periodic flush only returns full buffers, which CUPTI's worker thread
   returns anyway: nothing the application can tell apart. */
int cuptiActivityFlushPeriod(uint32_t time) {
  if (_cupti_shared())
    return 0;
  _CUPTI_REAL(cuptiActivityFlushPeriod, int (*)(uint32_t), (time));
}

int cuptiSubscribe(void **subscriber, void *callback, void *userdata) {
  if (_cupti_shared()) {
    _CUPTI_SYM(v2, _cupti_handle, "cuptiSubscribe_v2");
    struct _cupti_subscriber_params params = {.structSize = sizeof(params),
                                              .subscriberName = "application",
                                              .allowMultipleSubscribers = 1};
    _CUPTI_FORWARD(((int (*)(void **, void *, void *, struct _cupti_subscriber_params *))v2)(
        subscriber, callback, userdata, &params));
  }
  _CUPTI_REAL(cuptiSubscribe, int (*)(void **, void *, void *), (subscriber, callback, userdata));
}

int cuptiFinalize(void) {
  if (_cupti_shared()) {
    _CUPTI_SYM(unsubscribe, _cupti_handle, "cuptiUnsubscribe");
    pthread_mutex_lock(&_cupti_app_mutex);
    if (_cupti_app_subscriber)
      ((int (*)(void *))unsubscribe)(_cupti_app_subscriber);
    __atomic_store_n(&_cupti_app_subscriber, NULL, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&_cupti_app_mutex);
    return 0;
  }
  _CUPTI_REAL(cuptiFinalize, int (*)(void), ());
}

/* Make the CUPTI entry point jump to ours. Ours never call it back. */
static int _cupti_redirect(void *from, void *to) {
#if defined(__x86_64__)
  unsigned char code[12] = {0x48, 0xb8, 0, 0, 0,    0,
                            0,    0,    0, 0, 0xff, 0xe0}; /* movabs rax; jmp rax */
  memcpy(code + 2, &to, sizeof(to));
#elif defined(__aarch64__)
  uint32_t code[4] = {0x58000050, 0xd61f0200, 0, 0}; /* ldr x16, .+8; br x16 */
  memcpy(code + 2, &to, sizeof(to));
#else
  (void)to;
  return 0;
#endif
  uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
  uintptr_t start = (uintptr_t)from & ~(page - 1);
  size_t len = (uintptr_t)from + sizeof(code) - start;
  if (mprotect((void *)start, len, PROT_READ | PROT_WRITE | PROT_EXEC))
    return 0;
  memcpy(from, code, sizeof(code));
  mprotect((void *)start, len, PROT_READ | PROT_EXEC);
  __builtin___clear_cache((char *)from, (char *)from + sizeof(code));
  return 1;
}

static void _cupti_redirect_all(void) {
  static const struct {
    const char *name;
    void *ours;
  } entries[] = {
      {"cuptiActivityRegisterCallbacks", (void *)cuptiActivityRegisterCallbacks},
      {"cuptiActivityEnable", (void *)cuptiActivityEnable},
      {"cuptiActivityDisable", (void *)cuptiActivityDisable},
      {"cuptiActivityEnableAndDump", (void *)cuptiActivityEnableAndDump},
      {"cuptiActivityGetNextRecord", (void *)cuptiActivityGetNextRecord},
      {"cuptiActivityGetAttribute", (void *)cuptiActivityGetAttribute},
      {"cuptiActivitySetAttribute", (void *)cuptiActivitySetAttribute},
      {"cuptiActivityPushExternalCorrelationId", (void *)cuptiActivityPushExternalCorrelationId},
      {"cuptiActivityPopExternalCorrelationId", (void *)cuptiActivityPopExternalCorrelationId},
      {"cuptiActivityEnableDriverApi", (void *)cuptiActivityEnableDriverApi},
      {"cuptiActivityEnableRuntimeApi", (void *)cuptiActivityEnableRuntimeApi},
      {"cuptiActivityEnableHWTrace", (void *)cuptiActivityEnableHWTrace},
      {"cuptiActivityEnableLatencyTimestamps", (void *)cuptiActivityEnableLatencyTimestamps},
      {"cuptiActivityEnableAllSyncRecords", (void *)cuptiActivityEnableAllSyncRecords},
      {"cuptiActivityEnableCudaEventDeviceTimestamps",
       (void *)cuptiActivityEnableCudaEventDeviceTimestamps},
      {"cuptiActivityEnableDeviceGraph", (void *)cuptiActivityEnableDeviceGraph},
      {"cuptiActivityFlushPeriod", (void *)cuptiActivityFlushPeriod},
      {"cuptiSubscribe", (void *)cuptiSubscribe},
      {"cuptiFinalize", (void *)cuptiFinalize},
  };
  /* Linked with the application: CUPTI's come after ours */
  void *h = _cupti_global ? RTLD_NEXT : _cupti_handle;
  for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); i++) {
    void *f = dlsym(h, entries[i].name);
    if (f && f != entries[i].ours && _cupti_redirect(f, entries[i].ours))
      _cupti_redirected = 1;
  }
}
