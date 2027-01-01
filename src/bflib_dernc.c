/******************************************************************************/
// Bullfrog Engine Emulation Library - for use to remake classic games like
// Syndicate Wars, Magic Carpet or Dungeon Keeper.
/******************************************************************************/
/** @file bflib_dernc.c
 *     Rob Northern Computing compression support.
 * @par Purpose:
 *     Decompress RNC data, load disk files with decompression.
 * @par Comment:
 *     Modified version of the Jon Skeet's code.
 * @author   Tomasz Lis, Jon Skeet
 * @date     10 Feb 2008 - 30 Dec 2008
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#define INTERNAL
#include "pre_inc.h"
#include "bflib_dernc.h"

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <winsock.h>
#else
#include <arpa/inet.h>
#endif

#include "bflib_basics.h"
#include "bflib_fileio.h"
#include "globals.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned long bitbuf;           /* holds between 16 and 32 bits */
    int bitcount;               /* how many bits does bitbuf hold? */
} bit_stream;

typedef struct {
    int num;                   /* number of nodes in the tree */
    struct {
    unsigned long code;
    int codelen;
    int value;
    } table[32];
} huf_table;

#pragma pack(1)
typedef struct {
    uint32_t signature;
    uint32_t unpacked_size;
    uint32_t packed_size;
    uint16_t unpacked_crc32;
    uint16_t packed_crc32;
    uint16_t unused_header_field;
} rnc_header;
#pragma pack()

static void read_huftable (huf_table *h, bit_stream *bs,
                   unsigned char **p, unsigned char *pend);
static long huf_read (huf_table *h, bit_stream *bs,
                   unsigned char **p,unsigned char *pend);

static void bitread_init (bit_stream *bs, unsigned char **p, unsigned char *pend);
static void bitread_fix (bit_stream *bs, unsigned char **p, unsigned char *pend);
static unsigned long bit_peek (bit_stream *bs, unsigned long mask);
static void bit_advance (bit_stream *bs, int n,
                   unsigned char **p, unsigned char *pend);
static unsigned long bit_read (bit_stream *bs, unsigned long mask,
                   int n, unsigned char **p, unsigned char *pend);

static unsigned long mirror(unsigned long x, int n);

// Decompress a packed data block. Returns the unpacked length if
// successful, or negative error codes if not.

// If COMPRESSOR is defined, it also returns the leeway number
// (which gets stored at offset 16 into the compressed-file header)
// in `*leeway', if `leeway' isn't NULL.
long rnc_unpack (const void *packed, void *unpacked, unsigned int flags
#ifdef COMPRESSOR
         , int32_t *leeway
#endif
         )
{
    rnc_header header;
    unsigned char *input = ((unsigned char *)packed) + RNC_HEADER_LEN;
    unsigned char *output = (unsigned char *)unpacked;
#ifdef COMPRESSOR
    long lee = 0;
#endif

    memcpy(&header, packed, sizeof(header));

    if (header.signature != RNC_SIGNATURE) {
        if (!(flags & RNC_IGNORE_HEADER_VAL_ERROR)) {
            return RNC_HEADER_VAL_ERROR;
        }
    }

    // flip big-endian values
    header.packed_size = ntohl(header.packed_size);
    header.packed_crc32 = ntohs(header.packed_crc32);
    header.unpacked_size = ntohl(header.unpacked_size);
    header.unpacked_crc32 = ntohs(header.unpacked_crc32);

    if ((header.unpacked_size>(1<<30))||(header.packed_size>(1<<30))) {
        return RNC_HEADER_VAL_ERROR;
    }
    unsigned char* outputend = output + header.unpacked_size;
    unsigned char* inputend = input + header.packed_size;

    // Check the packed-data CRC. Also save the unpacked-data CRC
    // for later.

    if (rnc_crc(input, header.packed_size) != header.packed_crc32) {
        if (!(flags & RNC_IGNORE_PACKED_CRC_ERROR)) {
            return RNC_PACKED_CRC_ERROR;
        }
    }

    bit_stream bs;
    bitread_init(&bs, &input, inputend);
    bit_advance (&bs, 2, &input, inputend);      // discard first two bits

   // Process chunks.

  while (output < outputend)
  {
#ifdef COMPRESSOR
      long this_lee;
#endif
      unsigned long ch_count;
      if (inputend - input < 6)
      {
          if (!(flags&RNC_IGNORE_HUF_EXCEEDS_RANGE))
              return RNC_HUF_EXCEEDS_RANGE;
            else
              {output=outputend;ch_count=0;break;}
      }
      huf_table raw = {0};
      read_huftable(&raw, &bs, &input, inputend);
      huf_table dist = {0};
      read_huftable(&dist, &bs, &input, inputend);
      huf_table len = {0};
      read_huftable(&len, &bs, &input, inputend);
      ch_count = bit_read (&bs, 0xFFFF, 16, &input, inputend);

      while (1)
      {
          long length = huf_read(&raw, &bs, &input, inputend);
          if (length == -1)
          {
              if (!(flags & RNC_IGNORE_HUF_DECODE_ERROR))
                  return RNC_HUF_DECODE_ERROR;
              else
              {
                  output = outputend;
                  ch_count = 0;
                  break;
              }
            }
        if (length)
        {
            while (length--)
            {
                if ((input>=inputend)||(output>=outputend))
                   {
                   if (!(flags&RNC_IGNORE_HUF_EXCEEDS_RANGE))
                       return RNC_HUF_EXCEEDS_RANGE;
                   else
                       {output=outputend;ch_count=0;break;}
                   }
                *output++ = *input++;
            }
            bitread_fix (&bs, &input, inputend);
        }
        if (--ch_count <= 0)
            break;

        long posn = huf_read(&dist, &bs, &input, inputend);
        if (posn == -1)
        {
            if (!(flags&RNC_IGNORE_HUF_DECODE_ERROR))
                return RNC_HUF_DECODE_ERROR;
            else
                {output=outputend;ch_count=0;break;}
        }
        length = huf_read (&len, &bs, &input,inputend);
        if (length == -1)
        {
            if (!(flags&RNC_IGNORE_HUF_DECODE_ERROR))
                return RNC_HUF_DECODE_ERROR;
            else
                {output=outputend;ch_count=0;break;}
        }
        posn += 1;
        length += 2;
        while (length--)
        {
            if (((output-posn)<(unsigned char *)unpacked)
             || ((output-posn)>(unsigned char *)outputend)
             || ((output)<(unsigned char *)unpacked)
             || ((output)>(unsigned char *)outputend))
            {
                   if (!(flags&RNC_IGNORE_HUF_EXCEEDS_RANGE))
                       return RNC_HUF_EXCEEDS_RANGE;
                   else
                       {output=outputend-1;ch_count=0;break;}
            }
            *output = output[-posn];
            output++;
        }
#ifdef COMPRESSOR
        this_lee = (inputend - input) - (outputend - output);
        if (lee < this_lee)
            lee = this_lee;
#endif
      }
  }

    if (outputend != output)
    {
        if (!(flags&RNC_IGNORE_FILE_SIZE_MISMATCH))
            return RNC_FILE_SIZE_MISMATCH;
    }

#ifdef COMPRESSOR
    if (leeway)
        *leeway = lee;
#endif

    // Check the unpacked-data CRC.

    if (rnc_crc(unpacked, header.unpacked_size) != header.unpacked_crc32)
    {
        if (!(flags&RNC_IGNORE_UNPACKED_CRC_ERROR))
            return RNC_UNPACKED_CRC_ERROR;
    }

    return header.unpacked_size;
}

// Read a Huffman table out of the bit stream and data stream given.
static void read_huftable (huf_table *h, bit_stream *bs,
                          unsigned char **p, unsigned char *pend)
{
    int i;

    int leaflen[32];
    // big-endian form of code
    int num = bit_read(bs, 0x1F, 5, p, pend);
    if (!num)
        return;

    int leafmax = 1;
    for (i=0; i<num; i++)
    {
        leaflen[i] = bit_read (bs, 0x0F, 4, p, pend);
        if (leafmax < leaflen[i])
            leafmax = leaflen[i];
    }

    unsigned long codeb = 0L;
    int k = 0;
    for (i=1; i<=leafmax; i++)
    {
        for (int j = 0; j < num; j++)
            if (leaflen[j] == i)
            {
                h->table[k].code = mirror(codeb, i);
                h->table[k].codelen = i;
                h->table[k].value = j;
                codeb++;
                k++;
            }
    codeb <<= 1;
    }

    h->num = k;
}

// Read a value out of the bit stream using the given Huffman table.
static long huf_read (huf_table *h, bit_stream *bs,
                   unsigned char **p,unsigned char *pend)
{
    int i;

    for (i=0; i<h->num; i++)
    {
        unsigned long mask = (1 << h->table[i].codelen) - 1;
        if (bit_peek(bs, mask) == h->table[i].code)
            break;
    }
    if (i == h->num)
        return -1;
    bit_advance (bs, h->table[i].codelen, p, pend);

    unsigned long val = h->table[i].value;

    if (val >= 2)
    {
        val = 1 << (val-1);
        val |= bit_read (bs, val-1, h->table[i].value - 1, p, pend);
    }
    return val;
}

// Initialises a bit stream with the first two bytes of the packed
// data.
// Checks pend for proper buffer pointers range.
static void bitread_init (bit_stream *bs, unsigned char **p, unsigned char *pend)
{
    if (pend-(*p) >= 0)
        bs->bitbuf = lword (*p);
    else
        bs->bitbuf = 0;
    bs->bitcount = 16;
}

// Fixes up a bit stream after literals have been read out of the
// data stream.
// Checks pend for proper buffer pointers range.
static void bitread_fix (bit_stream *bs, unsigned char **p, unsigned char *pend)
{
    bs->bitcount -= 16;
    bs->bitbuf &= (1<<bs->bitcount)-1; // remove the top 16 bits
    if (pend-(*p) >= 0)
        bs->bitbuf |= (lword(*p)<<bs->bitcount);// replace with what's at *p
    bs->bitcount += 16;
}

// Returns some bits.
static unsigned long bit_peek (bit_stream *bs, unsigned long mask)
{
    return bs->bitbuf & mask;
}

// Advances the bit stream.
// Checks pend for proper buffer pointers range.
static void bit_advance (bit_stream *bs, int n, unsigned char **p, unsigned char *pend)
{
    bs->bitbuf >>= n;
    bs->bitcount -= n;
    if (bs->bitcount < 16)
    {
        (*p) += 2;
        if (pend-(*p) >= 0)
            bs->bitbuf |= (lword(*p)<<bs->bitcount);
        bs->bitcount += 16;
    }
}

// Reads some bits in one go (ie the above two routines combined).
static unsigned long bit_read (bit_stream *bs, unsigned long mask,
                   int n, unsigned char **p, unsigned char *pend)
{
    unsigned long result = bit_peek (bs, mask);
    bit_advance (bs, n, p, pend);
    return result;
}

// Mirror the bottom n bits of x.
static unsigned long mirror (unsigned long x, int n) {
    unsigned long top = 1 << (n - 1);
    unsigned long bottom = 1;
    while (top > bottom)
    {
        unsigned long mask = top | bottom;
        unsigned long masked = x & mask;
        if (masked != 0 && masked != mask)
            x ^= mask;
        top >>= 1;
        bottom <<= 1;
    }
    return x;
}

unsigned short crctab[256];
short crctab_ready=false;

// Calculate a CRC, the RNC way
long rnc_crc(void *data, unsigned long len)
{
  unsigned short val;
  unsigned char *p = (unsigned char *)data;
  //computing CRC table
  if (!crctab_ready)
  {
      for (int i = 0; i < 256; i++)
      {
          val = i;

          for (int j = 0; j < 8; j++)
          {
              if (val & 1)
                  val = (val >> 1) ^ 0xA001;
              else
                  val = (val >> 1);
          }
          crctab[i] = val;
    }
  crctab_ready=true;
  }

  val = 0;
  while (len--)
  {
     val ^= *p++;
     val = (val >> 8) ^ crctab[val & 0xFF];
  }
  return val;
}

/* During a stats load, hand ordinary config bytes from the length probe
 * to the following read. Only the optional multi-file cache keeps them
 * for the later pass over the same names. RNC keeps its regular loader.
 * Neither mode retains anything across a mod change. */
struct ConfigRead {
    char *path;
    void *data;
    long len;
};
static __thread struct ConfigRead *reads;
static __thread unsigned read_bytes, read_slots;
#define READ_SLOTS 1024
void config_reads_begin(void)
{
    const char *v = getenv("KFX_CONFIG_READS");
    if (reads || (v && !atoi(v))) return;
    read_slots = v ? READ_SLOTS : 1;
    reads = calloc(read_slots, sizeof(*reads));
}

static void config_read_release(struct ConfigRead *entry)
{
    read_bytes -= entry->len;
    free(entry->path);
    free(entry->data);
    memset(entry, 0, sizeof(*entry));
}

void config_reads_end(void)
{
    if (!reads) return;
    for (unsigned i = 0; i < read_slots; i++)
        config_read_release(&reads[i]);
    free(reads);
    reads = NULL;
    read_slots = 0;
    read_bytes = 0;
}

static struct ConfigRead *config_entry(const char *path)
{
    if (!reads || !path) return NULL;
    size_t len = strlen(path);
    if (len < 4 || (strcmp(path+len-4, ".cfg") && (len < 5 || strcmp(path+len-5, ".toml")))) return NULL;
    if (read_slots == 1) {
        if (reads->path && strcmp(reads->path, path)) config_read_release(reads);
        return reads;
    }
    unsigned h = 0;
    for (size_t i = 0; i < len; i++) h = h * 33 + (unsigned char)path[i];
    struct ConfigRead *e = &reads[h % READ_SLOTS];
    return !e->path || strcmp(e->path, path) == 0 ? e : NULL;
}

long LbFileLengthRnc(const char *fname)
{
    struct ConfigRead *entry = config_entry(fname);
    if (entry && entry->data) return entry->len;
    long flength;
    TbFileHandle handle = LbFileOpen(fname, Lb_FILE_MODE_READ_ONLY);
    if (!handle) {
        return -1;
    }
#if (BFDEBUG_LEVEL > 19)
    LbSyncLog("%s: file opened\n", fname);
#endif
    rnc_header header = {0};
    const int header_bytes = LbFileRead(handle, &header, sizeof(header));
    if (header_bytes <= 0)
    {
#if (BFDEBUG_LEVEL > 19)
        LbSyncLog("%s: cannot read even %d bytes\n", fname, sizeof(header));
#endif
        LbFileClose(handle);
        return -1;
    }
    if (header.signature == RNC_SIGNATURE)
    {
#if (BFDEBUG_LEVEL > 19)
        LbSyncLog("%s: file size from RNC header: %u bytes\n", fname, header.packed_size);
#endif
        // A truncated archive can still advertise the full unpacked palette size.
        const long disk_size = LbFileLengthHandle(handle);
        if (header_bytes != RNC_HEADER_LEN || disk_size < RNC_HEADER_LEN ||
            ntohl(header.packed_size) > (unsigned long)(disk_size - RNC_HEADER_LEN)) {
            LbFileClose(handle);
            return -1;
        }
        flength = ntohl(header.unpacked_size);
    } else {
#if (BFDEBUG_LEVEL > 19)
        LbSyncLog("%s: file is not RNC\n", fname);
#endif
        flength = LbFileLengthHandle(handle);
        if (entry && flength > 0 && flength <= 1048576 && read_bytes + flength <= (8u << 20)) {
            void *bytes = malloc(flength);
            if (bytes && LbFileSeek(handle, 0, Lb_FILE_SEEK_BEGINNING) >= 0 &&
                LbFileRead(handle, bytes, flength) == flength && (entry->path = strdup(fname)) != NULL) {
                entry->data = bytes;
                entry->len = flength;
                read_bytes += flength;
            } else free(bytes);
        }
    }
    LbFileClose(handle);
    return flength;
}

long UnpackM1(void * buffer, ulong bufsize)
{
    if (bufsize < sizeof(rnc_header))
        return 0;
    long retcode;
    rnc_header header;
    memcpy(&header, buffer, sizeof(header));
    //If file isn't compressed - return with zero
    if (header.signature != RNC_SIGNATURE)
        return 0;

    // flip big-endian values
    header.packed_size = ntohl(header.packed_size);
    header.packed_crc32 = ntohs(header.packed_crc32);
    header.unpacked_size = ntohl(header.unpacked_size);
    header.unpacked_crc32 = ntohs(header.unpacked_crc32);
    void * unpacked = calloc(header.unpacked_size, 1);
    if (unpacked==NULL) return -1;
    retcode = rnc_unpack(buffer, unpacked, 0);
    if (header.unpacked_size > bufsize) {
        memcpy(buffer, unpacked, bufsize);
    } else {
        memcpy(buffer, unpacked, header.unpacked_size);
    }
    free(unpacked);
    return retcode;
}

static long file_load_at(const char *fname, void *buffer, unsigned long expected)
{
  long filelength = LbFileLengthRnc(fname);
  struct ConfigRead *entry = config_entry(fname);
  if (expected && (filelength <= 0 || (unsigned long)filelength != expected)) {
      if (entry && read_slots == 1) config_read_release(entry);
      return -1;
  }
  if (entry && entry->data) {
      memcpy(buffer, entry->data, filelength);
      if (read_slots == 1) config_read_release(entry);
      return filelength;
  }
  TbFileHandle handle = NULL;
  if (filelength > 0)
  {
      handle = LbFileOpen(fname,Lb_FILE_MODE_READ_ONLY);
  }
  int read_status=-1;
  if (handle)
  {
      read_status=LbFileRead(handle, buffer, filelength);
      LbFileClose(handle);
  }
  if (read_status==-1)
  {
      ERRORLOG("Couldn't read \"%s\", expected size %ld, errno %d",fname,filelength, (int)errno);
      return -1;
  }
  /* Plain files must have been read in full. For packed files the read
     can legitimately be shorter, so validate the actual header and bytes. */
  rnc_header header = {0};
  if (read_status >= RNC_HEADER_LEN)
      memcpy(&header, buffer, sizeof(header));
  if (header.signature == RNC_SIGNATURE) {
      if (ntohl(header.unpacked_size) != (unsigned long)filelength ||
          ntohl(header.packed_size) > (unsigned long)(read_status - RNC_HEADER_LEN))
          return -1;
  } else if (read_status != filelength) {
      return -1;
  }
  long unp_length = UnpackM1(buffer, filelength);
  long result;
  if ( unp_length >= 0 )
  {
      if (unp_length!=0)
        result = unp_length;
      else
        result = filelength;
  } else
  {
      ERRORLOG("ERROR decompressing \"%s\"",fname);
      result = -1;
  }
  return result;
}

long LbFileLoadAt(const char *fname, void *buffer)
{
    return file_load_at(fname, buffer, 0);
}

int LbFileLoadExact(const char *fname, void *buffer, unsigned long bytes)
{
    if (!buffer || !bytes)
        return 0;
    const long got = file_load_at(fname, buffer, bytes);
    return got > 0 && (unsigned long)got == bytes;
}

long LbFileSaveAt(const char *fname, const void *buffer,unsigned long len)
{
  TbFileHandle handle = LbFileOpen(fname, Lb_FILE_MODE_NEW);
  if (!handle) {
    return -1;
  }
  int result=LbFileWrite(handle,buffer,len);
  LbFileClose(handle);
  return result;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
