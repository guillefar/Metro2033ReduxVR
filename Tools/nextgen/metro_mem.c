/* Read-only inspector for a running Metro Next-Gen process. Runs outside the game,
 * in the same Wine prefix; opens the process with query/read rights only.
 *   metro_mem.exe [--exe name] [--wait s] dump <out.bin>      whole module image, offset == RVA
 *   metro_mem.exe [--exe name] peek <rva hex> <len hex>       hex bytes at module+rva
 *   metro_mem.exe [--exe name] read <address hex> <len hex>   hex bytes at an absolute address
 */
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NG_TIMESTAMP 0x6ADB4A67u
#define NG_IMAGE     0x15A9000u
#define MARKER_RVA   0x6C3200u   /* render_view::set_camera */
static const unsigned char marker[] = {0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x74,0x24,0x18};

static HANDLE open_process(const char *name)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), p = NULL;
    PROCESSENTRY32 e; e.dwSize = sizeof e;
    if (s == INVALID_HANDLE_VALUE) return NULL;
    if (Process32First(s, &e)) do {
        if (!_stricmp(e.szExeFile, name)) {
            p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, e.th32ProcessID);
            if (p) { fprintf(stderr, "pid %lu\n", e.th32ProcessID); break; }
        }
    } while (Process32Next(s, &e));
    CloseHandle(s);
    return p;
}

static int rd(HANDLE p, unsigned long long a, void *b, SIZE_T n)
{
    SIZE_T got = 0;
    return ReadProcessMemory(p, (const void *)a, b, n, &got) && got == n;
}

int main(int argc, char **argv)
{
    const char *name = "metro.exe"; int wait = 0, i = 1, metro;
    while (i + 1 < argc && !strncmp(argv[i], "--", 2)) {
        if (!strcmp(argv[i], "--exe")) name = argv[i + 1];
        else if (!strcmp(argv[i], "--wait")) wait = atoi(argv[i + 1]);
        i += 2;
    }
    if (argc - i < 2) { fprintf(stderr, "usage: metro_mem [--exe n] [--wait s] dump out | peek rva len | read addr len\n"); return 2; }

    HANDLE p = NULL; HMODULE m = NULL; DWORD need; unsigned char h[0x1000];
    for (int t = 0;; t++) {
        if (!p) p = open_process(name);
        if (p && EnumProcessModules(p, &m, sizeof m, &need) && rd(p, (unsigned long long)m, h, sizeof h)) break;
        if (t >= wait) { fprintf(stderr, "%s: %s\n", name, p ? "cannot read module" : "not running"); return 3; }
        Sleep(1000);
    }
    unsigned long long base = (unsigned long long)m;
    DWORD pe = *(DWORD *)(h + 0x3C);
    if (pe > sizeof h - 0x100) { fprintf(stderr, "bad PE header\n"); return 4; }
    DWORD stamp = *(DWORD *)(h + pe + 8), size = *(DWORD *)(h + pe + 24 + 56);
    fprintf(stderr, "base %llx timestamp %08lX image %lX\n", base, stamp, size);
    metro = !_stricmp(name, "metro.exe");
    if (metro && (stamp != NG_TIMESTAMP || size != NG_IMAGE)) { fprintf(stderr, "not the Next-Gen executable, stopping\n"); return 5; }

    if (!strcmp(argv[i], "dump")) {
        if (metro) {
            unsigned char b[sizeof marker]; int ok = 0;
            for (int t = 0; t <= wait && !ok; t++) {
                ok = rd(p, base + MARKER_RVA, b, sizeof b) && !memcmp(b, marker, sizeof b);
                if (!ok && t < wait) Sleep(1000);
            }
            fprintf(stderr, "code decrypted: %s\n", ok ? "yes" : "NO");
            if (!ok) return 6;
        }
        FILE *f = fopen(argv[i + 1], "wb"); unsigned char pg[4096]; DWORD bad = 0;
        if (!f) { fprintf(stderr, "cannot create output\n"); return 7; }
        for (DWORD o = 0; o < size; o += 4096) {
            if (!rd(p, base + o, pg, 4096)) { memset(pg, 0, 4096); bad++; }
            if (fwrite(pg, 1, 4096, f) != 4096) { fprintf(stderr, "write error\n"); return 8; }
        }
        if (fclose(f)) { fprintf(stderr, "write error\n"); return 8; }
        fprintf(stderr, "wrote %lu bytes, %lu unreadable pages\n", size, bad);
        return 0;
    }
    if (argc - i < 3) return 2;
    unsigned long long a = _strtoui64(argv[i + 1], NULL, 16); DWORD n = strtoul(argv[i + 2], NULL, 16);
    if (n > 0x100000) return 2;
    if (!strcmp(argv[i], "peek")) a += base; else if (strcmp(argv[i], "read")) return 2;
    unsigned char *b = malloc(n);
    if (!b || !rd(p, a, b, n)) { fprintf(stderr, "unreadable %llx\n", a); return 9; }
    for (DWORD k = 0; k < n; k++) printf("%s%02x%s", k % 16 ? " " : "", b[k], (k % 16 == 15 || k + 1 == n) ? "\n" : "");
    return 0;
}
