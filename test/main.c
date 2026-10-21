#include <xo-app/xa_test.h>

XA_SUITE_DECLARE(lines);
XA_SUITE_DECLARE(entry);
XA_SUITE_DECLARE(index);
XA_SUITE_DECLARE(paradise);

int main(int argc, char** argv)
{
    static const xa_test_suite suites[] = {
        XA_SUITE_REF(lines),    XA_SUITE_REF(entry), XA_SUITE_REF(index),
        XA_SUITE_REF(paradise), XA_SUITES_END,
    };
    return xa_test_main(argc, argv, suites);
}
