#include <stdio.h>
#include "calculator.h"

int main(void) {
    int result = calculator_add(10, 20);

    printf("Result: %d\n", result);

    if (result != 30) {
        return 1;
    }

    return 0;
}
