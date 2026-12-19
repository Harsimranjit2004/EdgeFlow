#include "calculator.h"

namespace {

class Calculator {
public:
    int add(int a, int b) const {
        return a + b;
    }
};

}

extern "C" int calculator_add(int a, int b) {
    Calculator calculator;
    return calculator.add(a, b);
}
