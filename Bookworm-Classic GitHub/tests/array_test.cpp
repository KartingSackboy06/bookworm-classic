// empty arrays must be fine to sort / copy (C# allows it; the bounds-checked operator[] used to fail on &a[0] of an empty array)
#include "cs_runtime.h"
#include <cstdio>
int main()
{
    auto* e = new cs::Array<int>(0);
    cs::ArrayUtil::Sort(e);
    auto* d = new cs::Array<int>(0);
    cs::Buffer::BlockCopy(e, 0, d, 0, 0);
    auto* f = new cs::Array<int>(3);
    (*f)[0] = 3; (*f)[1] = 1; (*f)[2] = 2;
    cs::ArrayUtil::Sort(f);
    if ((*f)[0] != 1 || (*f)[1] != 2 || (*f)[2] != 3) { std::printf("array_test FAILED\n"); return 1; }
    std::printf("array_test OK\n");
    return 0;
}
