#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <unistd.h>
extern "C" __attribute__((visibility("default"),noinline)) int ufr_probe_noop(int x) { return x+1; }
int main(int argc,char**argv){if(argc!=2)return 64;std::fprintf(stdout,"READY pid=%d\n",getpid());std::fflush(stdout);for(;;){std::ifstream f(argv[1]);if(f.good())break;std::this_thread::sleep_for(std::chrono::milliseconds(20));}int caught=0;for(int i=0;i<20;i++){try{throw std::runtime_error("unwind probe");}catch(const std::exception&){caught++;}}std::printf("CAUGHT %d\n",caught);std::fflush(stdout);std::ofstream result(std::string(argv[1])+".result");result<<"caught="<<caught<<"\n";result.close();return caught==20?0:3;}
