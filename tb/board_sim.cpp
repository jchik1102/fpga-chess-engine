// Runs the simulated board and connects its UART to standard input and output.
#include <cstdio>
#include <unordered_map>
#include <cstdlib>
#include <ctime>
#include <poll.h>
#include <unistd.h>
#include "Vboard_sim.h"
#include "verilated.h"
double sc_time_stamp() { return 0; }
int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    auto *top = new Vboard_sim;
    unsigned long long cycles = 0, idle = 0, last = 0;
    unsigned char in[4096];
    int at = 0, n = 0;
    bool open = true;
    const char *profile = getenv("PROFILE");
    std::unordered_map<unsigned, std::pair<unsigned long long, unsigned long long>> spent;
    unsigned long long since = 0;
    clock_t t0 = clock();
    top->pll_locked = 1; top->KEY = 3; top->host_wr = 0; top->host_rd = 0; top->clk = 0;
    for (;;) {
        top->clk = 0;
        top->eval();
        top->host_wr = at < n && !top->host_full && top->ready;
        if (top->host_wr) { top->host_wdata = in[at++]; idle = 0; }
        top->host_rd = !top->host_empty;
        if (top->host_rd) {
            putchar(top->host_rdata); idle = 0;
            last = last << 8 | top->host_rdata;
            if (top->host_rdata == '\n') fflush(stdout);
            if ((last & 0xffffffff) == 0x4259450a) break;
        }
        top->eval();
        top->clk = 1;
        top->eval();
        cycles++; idle++; since++;
        if (profile && top->retired) { auto &p = spent[top->retired_pc]; p.first += since; p.second++; since = 0; }
        if (top->halted) { fprintf(stderr, "CPU halted at %llu\n", cycles); break; }
        if (at == n && (cycles & 1023) == 0) {
            pollfd p = {0, POLLIN, 0};
            if (open && poll(&p, 1, 0) > 0) {
                n = (int)read(0, in, sizeof in); at = 0;
                if (n <= 0) { n = 0; open = false; }
            } else if (!open && idle > 30000000) { fprintf(stderr, "silent for 30 million cycles\n"); break; }
        }
    }
    if (profile) {
        FILE *f = fopen(profile, "w");
        for (auto &p : spent) fprintf(f, "%x %llu %llu\n", p.first, p.second.first, p.second.second);
        fclose(f);
    }
    double s = double(clock() - t0) / CLOCKS_PER_SEC;
    fprintf(stderr, "board_sim: %llu cycles, %.0f per second\n", cycles, cycles / s);
    delete top;
}
