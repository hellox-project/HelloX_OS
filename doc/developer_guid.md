For kernel development, please use Microsoft Visual Studio(above 17) open it directly, the solution file is under HelloX_OS/kernel directory. Now only MSVC is available for the kernel development.
For application development, please use GCC or clang, based on /hxlib and compiled into PE file, then use FTP service to update the PE file into HelloX, then load and run it(loadapp c:\ftp\yourapp.exe &).

