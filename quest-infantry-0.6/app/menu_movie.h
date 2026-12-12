#pragma once
#include "native_menu.h"
#include <fstream>
#include <memory>
// Worker-owned indexed movie; never decodes or reads files on the XR thread.
class MenuMovie {
public:
    void open(const std::filesystem::path&);
    std::shared_ptr<const MenuBitmap> frame(double seconds);
    double duration()const{return offsets.empty()?0:double(offsets.size()-1)/fps;}
private:
    std::ifstream file;
    std::vector<std::uint64_t> offsets;
    unsigned width=0,height=0,lastIndex=~0u;
    double fps=0;
    std::shared_ptr<const MenuBitmap> last;
};
