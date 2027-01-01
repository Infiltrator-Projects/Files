// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Format-neutral discovery and block I/O host for installed Common V2 modules.
 * Only Files (unprivileged UI) chooses a volume and asks to unmount it.
 * The host insists on an exclusive partition descriptor and invokes the
 * installed, root-owned filesystem module using Common's versioned ABI.
 */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <infiltratr/filesystem_format_choices_v2.h>
#include <infiltratr/filesystem_media_v2.h>
#include "physical_media.h"
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/fs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

typedef struct { int fd; uint64_t size; int write_started; } BlockHost;
typedef struct {
    int fd;
    void *image;
    const char *format_id;
    const IfsFsModuleApiV2 *api;
    const IfsFsCoreOpsV2 *core;
    const IfsFsVolumeOpsV2 *volume;
} Formatter;

static int read_at(void *arg, uint64_t offset, void *buffer, uint32_t bytes)
{
    BlockHost *h=(BlockHost *)arg;
    return h && buffer && offset<=h->size && bytes<=h->size-offset &&
           offset<=INT64_MAX && bytes<=INT64_MAX-offset &&
           pread(h->fd,buffer,bytes,(off_t)offset)==(ssize_t)bytes ? 0 : -1;
}
static int write_at(void *arg, uint64_t offset, const void *buffer, uint32_t bytes)
{
    BlockHost *h=(BlockHost *)arg;
    if(!h || !buffer || offset>h->size || bytes>h->size-offset ||
       offset>INT64_MAX || bytes>INT64_MAX-offset) return -1;
    if(bytes) h->write_started=1;
    return pwrite(h->fd,buffer,bytes,(off_t)offset)==(ssize_t)bytes ? 0 : -1;
}
static void *host_alloc(void *arg,size_t bytes)
{
    (void)arg;
    return malloc(bytes);
}
static void host_free(void *arg,void *p)
{
    (void)arg;
    free(p);
}
static int flush_at(void *arg)
{
    BlockHost *h=(BlockHost *)arg;
    return h && fsync(h->fd)==0 ? 0 : -1;
}
static uint64_t clock_nanoseconds(clockid_t clock)
{
    struct timespec value;
    if(clock_gettime(clock,&value)!=0 || value.tv_sec<0 ||
       (uint64_t)value.tv_sec>UINT64_MAX/UINT64_C(1000000000)) return 0u;
    uint64_t seconds=(uint64_t)value.tv_sec*UINT64_C(1000000000);
    if(value.tv_nsec<0 || value.tv_nsec>=1000000000 ||
       (uint64_t)value.tv_nsec>UINT64_MAX-seconds) return 0u;
    return seconds+(uint64_t)value.tv_nsec;
}
static uint64_t monotonic_ns(void *arg)
{
    (void)arg;
    return clock_nanoseconds(CLOCK_MONOTONIC);
}
static uint64_t realtime_ns(void *arg)
{
    (void)arg;
    return clock_nanoseconds(CLOCK_REALTIME);
}
static int random_bytes(void *arg,void *destination,uint32_t bytes)
{
    unsigned char *output=destination;
    (void)arg;
    if(!output && bytes) return -1;
    while(bytes) {
        ssize_t count=getrandom(output,bytes,0);
        if(count<0 && errno==EINTR) continue;
        if(count<=0) return -1;
        output+=(size_t)count;
        bytes-=(uint32_t)count;
    }
    return 0;
}
static int trusted(int fd,int directory)
{
    struct stat st;
    return fstat(fd,&st)==0 && st.st_uid==0u && !(st.st_mode&0022u) &&
           (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}
static int parse_uint(const char *text, unsigned *value)
{
    char *end=NULL;
    unsigned long n;
    if (!text || *text<'0' || *text>'9') return -1;
    errno=0;
    n=strtoul(text,&end,10);
    if(errno || !end || *end || n>UINT_MAX) return -1;
    *value=(unsigned)n;
    return 0;
}
static int parse_sequence(const char *text,uint64_t *value)
{
    char *end=NULL;
    if(!text || !*text || strspn(text,"0123456789")!=strlen(text)) return -1;
    errno=0;
    unsigned long long n=strtoull(text,&end,10);
    if(errno || !end || *end || !n || n>UINT64_MAX) return -1;
    *value=(uint64_t)n;
    return 0;
}
static int module_directory(void)
{
    int system=open("/System",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(system<0) return -1;
    int libraries=trusted(system,1) ?
        openat(system,"Libraries",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC) : -1;
    close(system);
    if(libraries<0) return -1;
    int dir=trusted(libraries,1) ?
        openat(libraries,"Filesystems",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC) : -1;
    close(libraries);
    if(dir>=0 && !trusted(dir,1)) {close(dir);return -1;}
    return dir;
}

static int module_name_valid(const char *name)
{
    const size_t n=strnlen(name,NAME_MAX+1u);
    return n>3u && n<=NAME_MAX && name[0]!='.' && strcmp(name+n-3u,".so")==0 &&
           strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._- +")==n;
}

static int hosted_elf(int fd)
{
    Elf64_Ehdr h;
    return pread(fd,&h,sizeof h,0)==(ssize_t)sizeof h &&
           memcmp(h.e_ident,ELFMAG,SELFMAG)==0 && h.e_ident[EI_CLASS]==ELFCLASS64 &&
           h.e_ident[EI_DATA]==ELFDATA2LSB && h.e_machine==EM_X86_64 && h.e_type==ET_DYN;
}

static int formatter_api(Formatter *module,const char *expected_id)
{
    IfsFsModuleApiEntryV2 entry=NULL;
    void *symbol=dlsym(module->image,IFS_FS_COMMON_EXPORT_V2);
    _Static_assert(sizeof(symbol)==sizeof(entry),"dlsym pointer representation");
    if(!symbol) return -1;
    memcpy(&entry,&symbol,sizeof(entry));
    const IfsFsModuleApiV2 *api=entry();
    if(!api || !ifs_fs_api_v2_valid(api,expected_id ? expected_id : api->format_id) ||
       !(api->runtime_profiles&IFS_FS_PROFILE_HOSTED)) return -1;
    const IfsFsGroupHeaderV2 *volume=ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    if(!volume || !(volume->capabilities&IFS_FS_VOLUME_FORMAT)) return -1;
    module->api=api;
    module->format_id=api->format_id;
    module->core=(const IfsFsCoreOpsV2 *)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    module->volume=(const IfsFsVolumeOpsV2 *)volume;
    return 0;
}

static void close_formatter(Formatter *module)
{
    if(module->image) dlclose(module->image);
    if(module->fd>=0) close(module->fd);
    *module=(Formatter){.fd=-1};
}

static int load_formatter(int directory,const char *name,const char *expected_id,
                          Formatter *module)
{
    if(!module_name_valid(name)) return -1;
    module->fd=openat(directory,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    char path[64];
    if(module->fd>=0 && trusted(module->fd,0) && hosted_elf(module->fd) &&
       snprintf(path,sizeof(path),"/proc/self/fd/%d",module->fd)<(int)sizeof(path)) {
        module->image=dlopen(path,RTLD_NOW|RTLD_LOCAL);
        if(module->image && formatter_api(module,expected_id)==0) return 0;
    }
    close_formatter(module);
    return -1;
}

/* The original two-column list is a public CLI. The richer list adds the
 * variant, profile flags, request flags, selection mode and display name.
 * Provider strings have already been checked for tabs and line breaks. */
static int list_choices(const Formatter *module, const char *filename)
{
    const IfsFsFormatChoicesOpsV2 *choices = ifs_fs_format_choices_v2(module->api);
    if (choices) {
        for (uint32_t i = 0; ; ++i) {
            IfsFsFormatChoiceV2 choice = {.structure_bytes = sizeof(choice)};
            int rc = choices->get_choice(i, &choice);
            if (rc == IFS_FS_END) return i ? 0 : -1;
            if (rc != IFS_FS_OK || !ifs_fs_format_choice_v2_valid(&choice)) return -1;
            printf("%s\t%s\t%u\t%u\t%u\tchoice\t%s\n", module->format_id, filename,
                   choice.profile.format_variant, choice.profile.flags, choice.supported_format_flags,
                   choice.name);
            if (i == UINT32_MAX) return -1;
        }
    }
    const IfsFsFormatProfileOpsV2 *base = (const IfsFsFormatProfileOpsV2 *)
        ifs_fs_group_v2(module->api, IFS_FS_GROUP_FORMAT_PROFILE);
    IfsFsFormatProfileV2 profile = {.structure_bytes = sizeof(profile)};
    if (base && base->get_default(&profile) == IFS_FS_OK && ifs_fs_format_profile_v2_valid(&profile))
        printf("%s\t%s\t%u\t%u\t0\tdefault\t\n", module->format_id, filename,
               profile.format_variant, profile.flags);
    else printf("%s\t%s\t-\t0\t0\tmanual\t\n", module->format_id, filename);
    return 0;
}

static int list_formatters(int detail)
{
    const int fd=module_directory();
    if(fd<0) return 0;
    DIR *dir=fdopendir(fd);
    if(!dir) {close(fd);return 2;}
    int status = 0;
    struct dirent *item;
    while((item=readdir(dir))!=NULL) {
        Formatter module={.fd=-1};
        if(load_formatter(fd,item->d_name,NULL,&module)==0) {
            if (detail) {
                if (list_choices(&module, item->d_name) != 0) status = 2;
            } else printf("%s\t%s\n",module.format_id,item->d_name);
            close_formatter(&module);
        }
    }
    closedir(dir);
    return status;
}

/* Re-negotiate against the opened module after obtaining the device. The
 * UI catalogue may be stale. Unknown request flags must never reach a
 * provider merely because a caller supplied their numeric values. */
static int select_choice(const Formatter *module, uint32_t variant, uint32_t flags,
                         uint64_t bytes, const char *label, IfsFsFormatChoiceV2 *choice)
{
    const IfsFsFormatChoicesOpsV2 *choices = ifs_fs_format_choices_v2(module->api);
    if (!choices) {
        if (flags) return -1;
        choice->profile.probe_variant = choice->alternate_probe_variant = variant;
        const IfsFsFormatProfileOpsV2 *base = (const IfsFsFormatProfileOpsV2 *)
            ifs_fs_group_v2(module->api, IFS_FS_GROUP_FORMAT_PROFILE);
        IfsFsFormatProfileV2 def = {.structure_bytes = sizeof(def)};
        if (base && base->get_default(&def) == IFS_FS_OK &&
            ifs_fs_format_profile_v2_valid(&def) && def.format_variant == variant)
            choice->profile.probe_variant = choice->alternate_probe_variant = def.probe_variant;
        return 0;
    }
    for (uint32_t i = 0; ; ++i) {
        choice->structure_bytes = sizeof(*choice);
        if (choices->get_choice(i, choice) != IFS_FS_OK || !ifs_fs_format_choice_v2_valid(choice))
            return -1;
        const IfsFsFormatProfileV2 *p = &choice->profile;
        if (p->format_variant == variant) {
            return !(flags & ~choice->supported_format_flags) && bytes >= p->minimum_bytes &&
                   (!p->maximum_bytes || bytes <= p->maximum_bytes) &&
                   (!*label || (p->flags & IFS_FS_FORMAT_ACCEPTS_LABEL)) ? 0 : -1;
        }
        if (i == UINT32_MAX) return -1;
    }
}

static int format_and_verify(const Formatter *module,const IfsFsHostRuntimeV2 *io,
                             uint32_t variant,const char *label,uint32_t flags)
{
    IfsFsFormatChoiceV2 choice = {.structure_bytes = sizeof(choice)};
    if (select_choice(module, variant, flags, io->volume_bytes, label, &choice)) {
        fputs("The selected format options are unavailable for this volume\n", stderr);
        return 2;
    }
    int status=module->volume->format(io,variant,label,flags);
    if(status!=IFS_FS_OK) {
        fprintf(stderr,"%s formatter returned Common V2 error %d\n",module->format_id,status);
        return 1;
    }
    if(!((const BlockHost *)io->context)->write_started) {
        fprintf(stderr,"%s formatter reported success without writing\n",module->format_id);
        return 1;
    }
    IfsFsHostRuntimeV2 verify=*io;
    verify.capabilities=IFS_FS_HOST_READ_ONLY | (io->capabilities&IFS_FS_HOST_CLOCK);
    verify.write_at=NULL;
    verify.flush=NULL;
    uint32_t detected=0u;
    if(io->flush(io->context)!=0 || module->core->probe(&verify,&detected)!=IFS_FS_OK ||
       (detected!=choice.profile.probe_variant && detected!=choice.alternate_probe_variant)) {
        fprintf(stderr,"Could not flush or verify the new %s filesystem\n",module->format_id);
        return 1;
    }
    if (detected != choice.profile.probe_variant) {
        const IfsFsVolumeMediaOpsV2 *media = ifs_fs_volume_media_v2(module->api);
        IfsFsMediaTargetV2 target = {&verify, variant};
        IfsFsMediaInfoV2 info = {.structure_bytes = sizeof(info)};
        if (!media || !media->inspect || media->inspect(&target, &info) != IFS_FS_OK ||
            info.variant != variant) {
            fputs("Could not confirm the selected media layout\n", stderr);
            return 1;
        }
    }
    printf("%s partition formatted and verified\n",module->format_id);
    return 0;
}
int main(int argc,char **argv)
{
    unsigned wanted_major=0,wanted_minor=0,actual_major=0,actual_minor=0,variant=0,flags=0;
    uint64_t wanted_sequence=0,actual_sequence=0;
    int fd=-1,directory=-1,read_only=0,sector=0,result=2;
    unsigned long long capacity=0;
    struct stat st;
    char partition[120];
    BlockHost block={.fd=-1};
    IfsFsHostRuntimeV2 io={0};
    int physical_sector=0;
    Formatter module={.fd=-1};

    if(argc==2 && strcmp(argv[1],"--help")==0) {
        puts("Usage: files-volume-format --list-formats | --list-format-choices\n"
             "       pkexec \"/System/Commands/Files/Format Volume\" "
             "--format FORMAT_ID MODULE.so VARIANT /dev/PARTITION MAJOR MINOR DISK_SEQUENCE [LABEL [FLAGS]]");
        return 0;
    }
    if(argc==2 && strcmp(argv[1],"--list-formats")==0) return list_formatters(0);
    if(argc==2 && strcmp(argv[1],"--list-format-choices")==0) return list_formatters(1);
    if((argc<9 || argc>11) || strcmp(argv[1],"--format")!=0 ||
       !ifs_fs_format_id_valid(argv[2]) || !module_name_valid(argv[3]) ||
       parse_uint(argv[4],&variant)!=0 || (argc==11 && parse_uint(argv[10],&flags)!=0) || strncmp(argv[5],"/dev/",5)!=0 ||
       !argv[5][5] || strchr(argv[5]+5,'/') ||
       parse_uint(argv[6],&wanted_major)!=0 || parse_uint(argv[7],&wanted_minor)!=0 ||
       parse_sequence(argv[8],&wanted_sequence)!=0 ||
       geteuid()!=0) {
        fputs("Invalid or unauthorised volume format request\n",stderr);
        return 2;
    }
    directory=module_directory();
    if(directory<0 || load_formatter(directory,argv[3],argv[2],&module)!=0) {
        fprintf(stderr,"%s no longer provides trusted Common V2 formatting for %s\n",argv[3],argv[2]);
        goto done;
    }
    fd=open(argv[5],O_RDWR|O_EXCL|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0 || fstat(fd,&st)!=0 || !S_ISBLK(st.st_mode)) {
        fputs("Target is unavailable, mounted, linked or not a block device\n",stderr);
        goto done;
    }
    actual_major=major(st.st_rdev);
    actual_minor=minor(st.st_rdev);
    if(actual_major!=wanted_major || actual_minor!=wanted_minor) {
        fputs("Device identity changed since selection\n",stderr);
        goto done;
    }
    if(ioctl(fd,BLKGETDISKSEQ,&actual_sequence)!=0 || actual_sequence!=wanted_sequence) {
        fputs("Disk identity changed since selection\n",stderr);
        goto done;
    }
    if(snprintf(partition,sizeof partition,
                "/sys/dev/block/%u:%u/partition",actual_major,actual_minor)
                >=(int)sizeof partition || access(partition,F_OK)!=0) {
        fputs("Partition identity is unavailable; whole-disk target refused\n",stderr);
        goto done;
    }
    if(ioctl(fd,BLKROGET,&read_only)!=0 || read_only ||
       ioctl(fd,BLKSSZGET,&sector)!=0 ||
       sector<512 || sector>65536 || (sector&(sector-1)) ||
       ioctl(fd,BLKGETSIZE64,&capacity)!=0 ||
       capacity<(unsigned long long)sector ||
       capacity%(unsigned)sector!=0u) {
        fputs("Device is read-only or has invalid partition geometry\n",stderr);
        goto done;
    }
    block.fd=fd;
    block.size=(uint64_t)capacity;
    if(ioctl(fd,BLKPBSZGET,&physical_sector)!=0 ||
       physical_sector<sector || physical_sector>65536 ||
       (physical_sector&(physical_sector-1))) {
        fputs("Cannot verify physical sector geometry for Common V2\n",stderr);
        goto done;
    }
    io.abi_version=IFS_FS_HOST_ABI_V2;
    io.structure_bytes=sizeof(io);
    io.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE|IFS_FS_HOST_CLOCK;
    io.volume_bytes=block.size;
    io.logical_sector_bytes=(uint32_t)sector;
    io.physical_sector_bytes=(uint32_t)physical_sector;
    io.maximum_transfer_bytes=65536u;
    io.context=&block;
    io.read_at=read_at;
    io.write_at=write_at;
    io.flush=flush_at;
    io.allocate=host_alloc;
    io.release=host_free;
    io.monotonic_ns=monotonic_ns;
    io.realtime_ns=realtime_ns;
    io.random_bytes=random_bytes;
    if(!ifs_fs_host_v2_valid(&io)) {
        fputs("Invalid Common V2 host descriptor\n",stderr);
        goto done;
    }
    result=format_and_verify(&module,&io,variant,argc>=10 ? argv[9] : "",flags);
    /* A provider may reject a variant, label or geometry before writing. */
    if(result!=0 && !block.write_started) result=2;
done:
    if(fd>=0) close(fd);
    close_formatter(&module);
    if(directory>=0) close(directory);
    return result;
}
