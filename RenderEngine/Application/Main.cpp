

#include <iostream>
#include "Application/App.h"

int wmain()
{
    std::cout << "main booted" << std::endl;
    App app(960, 540);
    app.Run();

    return 0;
}
