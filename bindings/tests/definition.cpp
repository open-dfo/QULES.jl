// Loads the bundle named by the package's QULES_BUNDLE_DIR definition.
#include <cstdio>
#include <qules/qules.hpp>

int main() {
    try {
        qules::Runtime runtime(QULES_BUNDLE_DIR);
    } catch (const std::exception& e) {
        std::printf("FAIL %s: %s\n", QULES_BUNDLE_DIR, e.what());
        return 1;
    }
    std::printf("PASS %s\n", QULES_BUNDLE_DIR);
}
