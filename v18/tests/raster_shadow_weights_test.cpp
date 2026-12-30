#include <algorithm>
#include <cmath>
#include <iostream>

int main() {
    // Match the separable 3x3 tent used in the raster shadow shader.
    for (int iy = -100; iy <= 100; ++iy) {
        for (int ix = -100; ix <= 100; ++ix) {
            const double x = ix / 200.0, y = iy / 200.0;
            double reference = 0.0, visible = 0.0;
            for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
                const double w = (std::max)(0.0, 1.5 - std::abs(i-x)) *
                                 (std::max)(0.0, 1.5 - std::abs(j-y));
                reference += w;
                if ((i + j + 2) % 2) visible += w;
            }
            const double sum = (2.5 - std::abs(x)) * (2.5 - std::abs(y));
            if (std::abs(reference - sum) > 1e-12 ||
                std::abs(visible / reference - visible / sum) > 1e-12) {
                std::cerr << "Raster shadow weight normalization failed\n";
                return 1;
            }
        }
    }
    return 0;
}
