# brainCloud S2S C++ api

This is the brainCloud Server-To-Server C++ library.

Requirements:

- git or downloaded zip archive of brainCloudS2S library 
- Visual Studio 17 2022
- CMake https://cmake.org/
- vcpkg https://vcpkg.io/en/ - To get started with vcpkg and CMake check out [this page](https://learn.microsoft.com/en-us/vcpkg/get_started/get-started?pivots=shell-cmd)

### Important note: 
Once you have installed vcpkg, make sure you have an environment variable with the name of `VCPKG` set to the root path of your vcpkg installation. Without this CMake will not find the correct toolchain file.

In Powershell you can set the environment variable like so:
```bash
$env:VCPKG="C:/path/to/vcpkg"
```
In Windows Command Prompt:
```bash
set VCPKG=C:/path/to/vcpkg
```
In Unix terminal:
```bash
export VCPKG=/path/to/vcpkg
```

By default, this project uses Visual Studio to generate the project solution. You may choose other generators such as Ninja for faster builds by changing the generator value in the appropriate preset that you are using in the `CMakePresets.json` file.
Example:
```bash 
"generator": "Visual Studio 17 2022"
```
to 
```bash 
"generator": "Ninja"
```
You could also change this to another version of Visual Studio if needed.

## Building static library on Windows

Steps (Command lines are done in Powershell or Windows command prompt):

1.	Clone the repository somewhere on your machine, then cd into it
	```bash
	git clone https://github.com/getbraincloud/brainclouds2s-cpp
	cd brainclouds2s-cpp
	```
2.	Update submodules so thirdparty libraries are present when building.
	```bash
	git submodule update --init --recursive
	```
3.	Generate the solution using cmake and the appropriate preset, for windows we will use the `windows-default` preset. If you want to include the unit tests in the build, add the `-DBUILD_TESTS=ON` flag like so
	```bash
	cmake --preset=windows-default . -DBUILD_TESTS=ON
	```
4.	Once the solution is generated, cd into the build folder and build the library with cmake. Or you can build it by opening the generated solution in Visual Studio and directly building it from there. 
	```bash
	cd build
	cmake --build .
	```
	
This will build the static library into this output folder: `build/Debug`
 
## Adding the library source to your project:
```
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/brainclouds2s-cpp/cmake/")

add_subdirectory(brainclouds2s-cpp)

target_include_directories(${PROJECT_NAME} PRIVATE brainclouds2s-cpp/include)
target_link_libraries(${PROJECT_NAME} PRIVATE brainCloudS2S)
```

### libwebsockets

The library always builds with libwebsockets (it is used for RTT) and needs **4.3.0 or later**. It gets it in one of three ways:

1. **Your project provides it.** If your project already has a libwebsockets target **before** it calls `add_subdirectory(brainclouds2s-cpp)`, for example from `find_package(libwebsockets CONFIG REQUIRED)`, the library uses that one. Do this if your program uses libwebsockets itself, so it links only one copy. libwebsockets names its static library target `websockets` and its shared one `websockets_shared`; the library uses `websockets` if it exists, otherwise `websockets_shared`. If your project links `websockets_shared` and both exist, set `-DBCS2S_LIBWEBSOCKETS_TARGET=websockets_shared`.
2. **An installed copy.** Configure with `-DBCS2S_USE_SYSTEM_LIBWEBSOCKETS=ON` to find an installed libwebsockets with `find_package`. The same target choice applies, and `BCS2S_LIBWEBSOCKETS_TARGET` can pick the installed shared target.
3. **Downloaded (default).** Otherwise the library downloads libwebsockets v4.3.3 and builds it with OpenSSL.

An older libwebsockets fails the build with `brainCloudS2S requires libwebsockets 4.3.0 or later`. 4.3.0 is the oldest version the library is built and tested against, rather than the first version with the libwebsockets functions it uses. A libwebsockets your project provides can use either OpenSSL or mbedTLS; the library doesn't call the TLS library itself.

`Dockerfile.lws-minimum` builds the library and its unit tests against an installed libwebsockets 4.3.0, and builds `tests/consumer`, a small project that provides its own libwebsockets as in option 1, linking both the static and the shared target, with an OpenSSL and an mbedTLS libwebsockets.

### TLS and certificates

HTTP requests go through libcurl and RTT through libwebsockets. Both verify the server's certificate.

- **OpenSSL** is needed to build the downloaded libwebsockets. On Windows and macOS, vcpkg installs it from `vcpkg.json`. On Linux, install the development package, for example `libssl-dev` on Debian and Ubuntu.
- **CA certificates** come from the system: the Windows and macOS certificate stores, and the `ca-certificates` package on Linux. If curl finds no CA certificates, as in a container image without `ca-certificates`, the library uses the bundled `resources/cacerts.pem`, and RTT also adds that file to the system certificates. Its path is compiled in, so it is only found on the machine that built the library; set `CACERTS_FILE_PATH` to use a file at another location. In a container, install `ca-certificates`.
- Configuring with `-DSSL_ALLOW_SELFSIGNED=1` turns off certificate verification for HTTP and RTT, for testing against a server with a self-signed certificate. Don't ship a build made with it.
- The bundled mbedTLS and the `BC_USE_OPENSSL` option have been removed. `BC_USE_OPENSSL` is ignored with a warning.

## How to use in your code:
```
#include <brainclouds2s.h>
#include <json/json.h>

using namespace BrainCloud;

```

## Running Unit Tests 

Ensure you have generated the solution with this option: `-DBUILD_TESTS=ON`

Before running the Unit Tests, you must have a valid brainCloud app setup in the brainCloud portal, and create an ids.h file

The ids.h file should look like this:
```
serverUrl=https://api.braincloudservers.com/dispatcherv2
appId=[your-AppId]
secret=[your-App-Secret]
version=[your-version]
serverName=[your-server-name]
serverSecret=[your-server-secret]
s2sUrl=https://api.braincloudservers.com/s2sdispatcher
```
Make sure to change these values to your appropriate app values and that there are no trailing spaces. And place this file where you want to run your tests.

After your solution is built you can either run the Unit tests directly within Visual Studio, or you can run the tests build output file here `build/tests/Debug/testbcs2s.exe` - If you are running the .exe in this location, this is where you would put your ids.h file. If you are running the tests from Visual Studio, you would put your ids.h file in the `build/tests` folder instead of the `build/tests/Debug` folder. 
