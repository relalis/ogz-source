// Cross-platform entry point. The original Windows WinMain forwarded to GunzMain;
// on UNIX/macOS the SDL-based platform layer needs no HINSTANCE.
#include <string>

int GunzMain(void*, void*, char*, int);

int main(int argc, char** argv)
{
	std::string cmdline;
	for (int i = 1; i < argc; ++i)
	{
		if (i > 1) cmdline += " ";
		cmdline += argv[i];
	}
	return GunzMain(nullptr, nullptr, &cmdline[0], 1);
}
