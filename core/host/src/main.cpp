/* -*- coding: utf-8 -*-
 * vim: filetype=cpp
 *
 * This source file is subject to the MIT License
 * that is bundled with this package in the file LICENSE.txt.
 * It is also available through the Internet at this address:
 * https://opensource.org/license/mit
 *
 * @author	Sebastien LEGRAND
 * @license	MIT License
 *
 * @brief	Virtual Console - Basic Host Program
 */

// standard library headers
#include <filesystem>
#include <iostream>
#include <string>


// SDL
#include <SDL3/SDL_filesystem.h>

// program-specific includes
#include <argparse/argparse.hpp>
#include "vc/vc.h"
#include "host_config.h"
#include "console_runner.h"

//----- functions

// directory of the executable, wherever it was started from (PATH, symlink...);
// falls back to the argv[0] directory if SDL cannot tell
static std::filesystem::path executableDir(const char* argv0)
{
    // SDL_GetBasePath needs no SDL_Init and no display
    if (const char* base = SDL_GetBasePath()) {
        return std::filesystem::path(base);
    }
    return std::filesystem::path(argv0).parent_path();
}

//----- main entry
int main(int argc, char* argv[])
{
    HostConfig config;

    // the ROM-BIOS lives next to the executable by default
    const std::string defaultRom = (executableDir(argv[0]) / "rombios.sys").string();

    //--- command line parser
    argparse::ArgumentParser program("vchost", "0.1.0");

    // debug flag
    program.add_argument("--debug")
        .flag()     // .default_value(false).implicit_value(true)
        .help("Enable debug server");

    // debug port
    program.add_argument("--debug-port")
        .metavar("PORT")
        .nargs(1)
        .scan<'i', int>()
        .default_value(2600)
        .help("Debug listening port");

    // rombios
    program.add_argument("--rombios")
        .metavar("FILENAME")
        .default_value(defaultRom)
        .help("ROM-BIOS file (default: rombios.sys next to the executable)");

    // host-only: window scaled x2
    program.add_argument("--superscalar")
        .flag()
        .help("Open a 1280x768 window (display scaled x2)");

    // no sound output (the console still makes its samples)
    program.add_argument("--no-audio")
        .flag()
        .help("Open no audio device");

    // headless run
    program.add_argument("--frames")
        .metavar("N")
        .nargs(1)
        .scan<'i', int>()
        .default_value(0)
        .help("Run N frames without a window, then exit (0 = windowed)");

    // memory card (13 3.10)
    program.add_argument("--memcard")
        .metavar("FILE")
        .default_value(std::string{})
        .help("Memory card file (created formatted when missing)");
    program.add_argument("--memcard-readonly")
        .flag()
        .help("Insert the memory card write-protected; the file is never written");
    program.add_argument("--memcard-size")
        .metavar("MIB")
        .nargs(1)
        .scan<'i', int>()
        .default_value(16)
        .help("Size of a created memory card: 16, 32, 64 or 128 MiB");

    // name of the cartridge (optional: without one, the boot screen shows)
    program.add_argument("file")
        .nargs(argparse::nargs_pattern::optional)
        .default_value(std::string{})
        .help("cartridge file");

    // read the arguments
    try {
        program.parse_args(argc, argv);
    } catch (const std::exception& err) {
        std::cerr << err.what() << "\n";
        std::cerr << program;
        return EXIT_FAILURE;
    }

    // setup the configuration
    config.debug = program.get<bool>("--debug");
    config.debug_port = program.get<int>("--debug-port");
    config.rombios = program.get<std::string>("--rombios");
    config.cartridge = program.get<std::string>("file");
    config.superscalar = program.get<bool>("--superscalar");
    config.frames = program.get<int>("--frames");
    config.no_audio = program.get<bool>("--no-audio");
    config.memcard = program.get<std::string>("--memcard");
    config.memcard_readonly = program.get<bool>("--memcard-readonly");
    config.memcard_size = program.get<int>("--memcard-size");
    if (config.frames < 0) {
        std::cerr << "--frames must be >= 0 (got " << config.frames << ")\n";
        return EXIT_FAILURE;
    }

    if (config.memcard_size != 16 && config.memcard_size != 32
        && config.memcard_size != 64 && config.memcard_size != 128) {
        std::cerr << "--memcard-size must be 16, 32, 64 or 128 (got " << config.memcard_size << ")\n";
        return EXIT_FAILURE;
    }

    ConsoleRunner runner(config);
    return runner.run();
}
