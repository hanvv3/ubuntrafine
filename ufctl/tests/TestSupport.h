#pragma once
#include "CLIHandler.h"
#include "FakeUsb.h"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
inline void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
struct Runtime {
 std::string path;
 Runtime() { char pattern[]="/tmp/ufctl-tests-XXXXXX"; auto* p=mkdtemp(pattern); if(!p)throw std::runtime_error("mkdtemp"); path=p; setenv("XDG_RUNTIME_DIR",path.c_str(),1); }
 ~Runtime() { unlink((path+"/ubuntrafine-usb.lock").c_str()); rmdir(path.c_str()); }
};
struct Result { int code; std::string out,err; };
inline Result run(std::initializer_list<const char*> args) { std::vector<std::string> values{"ufctl"}; for(auto* arg:args) values.emplace_back(arg); std::vector<char*> argv; for(auto& value:values)argv.push_back(value.data()); std::ostringstream out,err; int code=run_cli(static_cast<int>(argv.size()),argv.data(),out,err); return {code,out.str(),err.str()}; }
inline void failed(const Result& r,int code) { if(r.code!=code)throw std::runtime_error("expected status "+std::to_string(code)+", got "+std::to_string(r.code)+": "+r.err); check(r.out.empty(),"failure polluted stdout"); check(!r.err.empty(),"failure needs diagnostic"); }
