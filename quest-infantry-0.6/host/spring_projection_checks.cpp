#include "../app/spring_contact_projection.h"
#include <iomanip>
#include <iostream>

int main() {
    std::cout << std::setprecision(10);
    obf2::Vec3f normal, correction, parent;
    while (std::cin >> normal.x >> normal.y >> normal.z
                    >> correction.x >> correction.y >> correction.z
                    >> parent.x >> parent.y >> parent.z) {
        const auto contact = projectSpringContact(normal, correction, parent);
        std::cout << contact.normal.x << ' ' << contact.normal.y << ' ' << contact.normal.z << ' '
                  << contact.offset.x << ' ' << contact.offset.y << ' ' << contact.offset.z << '\n';
    }
    return std::cin.eof() ? 0 : 1;
}
