// OpenCL execution test: builds CapCut-like 8x8 DCT kernel on an image, runs it, checks result vs CPU.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <link.h>

typedef int32_t cl_int; typedef uint32_t cl_uint; typedef void *H;
typedef struct { cl_uint order, type; } fmt_t;
typedef struct { cl_uint type; size_t w, h, d, as, rp, sp; cl_uint ml, ns; H buf; } desc_t;

static const char *SRC =
"__constant sampler_t SN = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_NEAREST;\n"
"__constant float A[64] = {0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,\n"
" 0.4904f,0.4157f,0.2778f,0.0975f,-0.0975f,-0.2778f,-0.4157f,-0.4904f,\n"
" 0.4619f,0.1913f,-0.1913f,-0.4619f,-0.4619f,-0.1913f,0.1913f,0.4619f,\n"
" 0.4157f,-0.0975f,-0.4904f,-0.2778f,0.2778f,0.4904f,0.0975f,-0.4157f,\n"
" 0.3536f,-0.3536f,-0.3536f,0.3536f,0.3536f,-0.3536f,-0.3536f,0.3536f,\n"
" 0.2778f,-0.4904f,0.0975f,0.4157f,-0.4157f,-0.0975f,0.4904f,-0.2778f,\n"
" 0.1913f,-0.4619f,0.4619f,-0.1913f,-0.1913f,0.4619f,-0.4619f,0.1913f,\n"
" 0.0975f,-0.2778f,0.4157f,-0.4904f,0.4904f,-0.4157f,0.2778f,-0.0975f};\n"
"__kernel void fast_dct_8x8(__read_only image2d_t src, __write_only image2d_t dst, int width, int height) {\n"
" int x = get_global_id(0), y = get_global_id(1); if (x*8 >= width || y*8 >= height) return;\n"
" int sx = x*8, sy = y*8; float xb[64]; float t[64];\n"
" for (int p=0;p<8;p++) for (int q=0;q<8;q++) xb[p*8+q] = read_imagef(src, SN, (int2)(sx+q, sy+p)).x;\n"
" for (int p=0;p<8;p++) for (int q=0;q<8;q++) { float s=0.f; for (int m=0;m<8;m++) s += A[p*8+m]*xb[m*8+q]; t[p*8+q]=s; }\n"
" for (int p=0;p<8;p++) for (int q=0;q<8;q++) { float s=0.f; for (int m=0;m<8;m++) s += t[p*8+m]*A[q*8+m];\n"
"   write_imagef(dst, (int2)(sx+q, sy+p), (float4)(s,0,0,1)); }\n"
"}\n";

static int cb(struct dl_phdr_info *i, size_t z, void *d) {
    if (i->dlpi_name && (strstr(i->dlpi_name, "CL") || strstr(i->dlpi_name, "CB") || strstr(i->dlpi_name, "llvm") || strstr(i->dlpi_name, "gsl")))
        printf("  loaded %s\n", i->dlpi_name);
    return 0;
}

int main(void) {
    void *lib = dlopen("/vendor/lib64/libOpenCL.so", RTLD_NOW);
    if (!lib) { printf("dlopen: %s\n", dlerror()); return 3; }
#define F(r, n, ...) r (*n)(__VA_ARGS__) = dlsym(lib, #n)
    F(cl_int, clGetPlatformIDs, cl_uint, H*, cl_uint*);
    F(cl_int, clGetDeviceIDs, H, uint64_t, cl_uint, H*, cl_uint*);
    F(cl_int, clGetDeviceInfo, H, cl_uint, size_t, void*, size_t*);
    F(H, clCreateContext, const intptr_t*, cl_uint, const H*, void*, void*, cl_int*);
    F(H, clCreateCommandQueue, H, H, uint64_t, cl_int*);
    F(H, clCreateProgramWithSource, H, cl_uint, const char**, const size_t*, cl_int*);
    F(cl_int, clBuildProgram, H, cl_uint, const H*, const char*, void*, void*);
    F(H, clCreateKernel, H, const char*, cl_int*);
    F(H, clCreateImage, H, uint64_t, const fmt_t*, const desc_t*, void*, cl_int*);
    F(cl_int, clSetKernelArg, H, cl_uint, size_t, const void*);
    F(cl_int, clEnqueueNDRangeKernel, H, H, cl_uint, const size_t*, const size_t*, const size_t*, cl_uint, const H*, H*);
    F(cl_int, clEnqueueReadImage, H, H, cl_uint, const size_t*, const size_t*, size_t, size_t, void*, cl_uint, const H*, H*);
    F(cl_int, clFinish, H);
    F(cl_int, clReleaseContext, H);

    H plat, dev; cl_int e; char b[256] = {0};
    clGetPlatformIDs(1, &plat, NULL); clGetDeviceIDs(plat, 4, 1, &dev, NULL);
    clGetDeviceInfo(dev, 0x102D, sizeof b, b, NULL); printf("driver: %.90s\n", b);
    dl_iterate_phdr(cb, NULL);
    H ctx = clCreateContext(NULL, 1, &dev, NULL, NULL, &e);
    H q = clCreateCommandQueue(ctx, dev, 0, &e);
    H prog = clCreateProgramWithSource(ctx, 1, &SRC, NULL, &e);
    e = clBuildProgram(prog, 1, &dev, "-cl-fast-relaxed-math", NULL, NULL);
    printf("build = %d\n", e); if (e) return 1;
    H k = clCreateKernel(prog, "fast_dct_8x8", &e);
    const int W = 256, Hh = 256;
    float *in = malloc(W * Hh * 4 * sizeof(float)), *out = calloc(W * Hh * 4, sizeof(float));
    for (int i = 0; i < W * Hh; i++) { in[i*4] = (float)((i * 37) % 255) / 255.f; in[i*4+1] = in[i*4+2] = 0; in[i*4+3] = 1; }
    fmt_t fm = {0x10B5 /*RGBA*/, 0x10DE /*FLOAT*/}; desc_t d = {0x10F1 /*2D*/, W, Hh, 1, 0, 0, 0, 0, 0, NULL};
    H src = clCreateImage(ctx, 4 | 32 /*READ_ONLY|COPY_HOST_PTR*/, &fm, &d, in, &e); if (e) { printf("img src %d\n", e); return 1; }
    H dst = clCreateImage(ctx, 2 /*WRITE_ONLY*/, &fm, &d, NULL, &e); if (e) { printf("img dst %d\n", e); return 1; }
    int w = W, h = Hh;
    clSetKernelArg(k, 0, sizeof(H), &src); clSetKernelArg(k, 1, sizeof(H), &dst);
    clSetKernelArg(k, 2, sizeof(int), &w); clSetKernelArg(k, 3, sizeof(int), &h);
    size_t gws[2] = {W / 8, Hh / 8};
    e = clEnqueueNDRangeKernel(q, k, 2, NULL, gws, NULL, 0, NULL, NULL); printf("enqueue = %d\n", e);
    size_t org[3] = {0, 0, 0}, reg[3] = {W, Hh, 1};
    e = clEnqueueReadImage(q, dst, 1, org, reg, 0, 0, out, 0, NULL, NULL); clFinish(q); printf("read = %d\n", e);
    // CPU reference
    static const float A[64] = {0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.3536f,0.4904f,0.4157f,0.2778f,0.0975f,-0.0975f,-0.2778f,-0.4157f,-0.4904f,0.4619f,0.1913f,-0.1913f,-0.4619f,-0.4619f,-0.1913f,0.1913f,0.4619f,0.4157f,-0.0975f,-0.4904f,-0.2778f,0.2778f,0.4904f,0.0975f,-0.4157f,0.3536f,-0.3536f,-0.3536f,0.3536f,0.3536f,-0.3536f,-0.3536f,0.3536f,0.2778f,-0.4904f,0.0975f,0.4157f,-0.4157f,-0.0975f,0.4904f,-0.2778f,0.1913f,-0.4619f,0.4619f,-0.1913f,-0.1913f,0.4619f,-0.4619f,0.1913f,0.0975f,-0.2778f,0.4157f,-0.4904f,0.4904f,-0.4157f,0.2778f,-0.0975f};
    double maxerr = 0;
    for (int by = 0; by < Hh / 8; by++) for (int bx = 0; bx < W / 8; bx++) {
        float xb[64], t[64];
        for (int p = 0; p < 8; p++) for (int qq = 0; qq < 8; qq++) xb[p*8+qq] = in[((by*8+p)*W + bx*8+qq)*4];
        for (int p = 0; p < 8; p++) for (int qq = 0; qq < 8; qq++) { float s = 0; for (int m = 0; m < 8; m++) s += A[p*8+m]*xb[m*8+qq]; t[p*8+qq] = s; }
        for (int p = 0; p < 8; p++) for (int qq = 0; qq < 8; qq++) { float s = 0; for (int m = 0; m < 8; m++) s += t[p*8+m]*A[qq*8+m];
            double err = fabs(s - out[((by*8+p)*W + bx*8+qq)*4]); if (err > maxerr) maxerr = err; }
    }
    printf("max error vs CPU = %g -> %s\n", maxerr, maxerr < 1e-3 ? "RESULT OK" : "RESULT WRONG");
    clReleaseContext(ctx);
    return maxerr < 1e-3 ? 0 : 1;
}
