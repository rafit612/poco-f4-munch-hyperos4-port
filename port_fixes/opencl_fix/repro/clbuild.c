// Minimal OpenCL build tester: clbuild <file.cl> [build options]
// Each run compiles one program in this process; parent script runs it per file.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <link.h>
static int cb(struct dl_phdr_info*i,size_t z,void*d){if(getenv("SHOWLIBS")&&i->dlpi_name&&(strstr(i->dlpi_name,"CL")||strstr(i->dlpi_name,"CB")||strstr(i->dlpi_name,"llvm")||strstr(i->dlpi_name,"gsl")||strstr(i->dlpi_name,"adreno")))printf("  loaded %s\n",i->dlpi_name);return 0;}

typedef int32_t cl_int; typedef uint32_t cl_uint; typedef void *H;
typedef cl_int (*GetPlat)(cl_uint, H*, cl_uint*);
typedef cl_int (*GetDev)(H, uint64_t, cl_uint, H*, cl_uint*);
typedef H (*CreateCtx)(const intptr_t*, cl_uint, const H*, void*, void*, cl_int*);
typedef H (*CreateProg)(H, cl_uint, const char**, const size_t*, cl_int*);
typedef cl_int (*Build)(H, cl_uint, const H*, const char*, void*, void*);
typedef cl_int (*BuildInfo)(H, H, cl_uint, size_t, void*, size_t*);
typedef cl_int (*Release)(H);
typedef cl_int (*DevInfo)(H, cl_uint, size_t, void*, size_t*);

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s file.cl [opts]\n", argv[0]); return 2; }
    const char *opts = argc > 2 ? argv[2] : "";
    const char *lp = getenv("CLLIB"); void *lib = dlopen(lp ? lp : "/vendor/lib64/libOpenCL.so", RTLD_NOW);
    if (!lib) { printf("dlopen failed: %s\n", dlerror()); return 3; }
#define S(t,n) t n = (t)dlsym(lib, #n)
    S(GetPlat, clGetPlatformIDs); S(GetDev, clGetDeviceIDs); S(CreateCtx, clCreateContext);
    S(CreateProg, clCreateProgramWithSource); S(Build, clBuildProgram);
    S(BuildInfo, clGetProgramBuildInfo); S(Release, clReleaseProgram); S(Release, clReleaseContext);
    S(DevInfo, clGetDeviceInfo);

    FILE *f = fopen(argv[1], "rb"); if (!f) { perror("open"); return 4; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *src = malloc(n + 1); fread(src, 1, n, f); src[n] = 0; fclose(f);

    H plat, dev; cl_uint np; cl_int err;
    clGetPlatformIDs(1, &plat, &np);
    clGetDeviceIDs(plat, 4 /*GPU*/, 1, &dev, NULL);
    char buf[256] = {0};
    clGetDeviceInfo(dev, 0x102D /*CL_DRIVER_VERSION*/, sizeof buf, buf, NULL);
    printf("driver: %s\n", buf); dl_iterate_phdr(cb,NULL);
    H ctx = clCreateContext(NULL, 1, &dev, NULL, NULL, &err);
    H prog = clCreateProgramWithSource(ctx, 1, (const char**)&src, NULL, &err);
    printf("build '%s' opts='%s' ...\n", argv[1], opts); fflush(stdout);
    err = clBuildProgram(prog, 1, &dev, opts, NULL, NULL);
    printf("clBuildProgram = %d\n", err);
    if (err) {
        size_t ls = 0; clGetProgramBuildInfo(prog, dev, 0x1183 /*LOG*/, 0, NULL, &ls);
        char *log = malloc(ls + 1); clGetProgramBuildInfo(prog, dev, 0x1183, ls, log, NULL); log[ls] = 0;
        printf("log:\n%.3000s\n", log);
    }
    clReleaseProgram(prog); printf("released program\n"); fflush(stdout);
    clReleaseContext(ctx); printf("released context OK\n");
    return err ? 1 : 0;
}
