#include <exception>
#include <iostream>
void exportPcvrText(const char*);
void exportSeatWheel(const char*);
int main(int argc,char** argv){try{
    if(argc!=3)return 2;exportPcvrText(argv[1]);exportSeatWheel(argv[2]);return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
