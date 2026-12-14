#pragma once
// ASCII boot banner printed to the serial console at startup (main.cpp).
// Generated from assets/logo.png; keep the ASCII/dot look.
//
// Lines end in CRLF ("\r\n"), not a bare LF: a raw terminal (e.g. PuTTY in its
// default mode) does not add the carriage return itself, so a LF-only banner
// "staircases" to the right and the title splits. CRLF renders correctly in
// any terminal.
static const char BOOT_BANNER[] =
    "\r\n"
    "\r\n"
    "\r\n"
    "                  :=*#%@@@%#+\r\n"
    "               -#@@@@@@@@@@@. +@*-\r\n"
    "             =@@@@@@@@@@@@@: *@@@@%-\r\n"
    "           .%@@@@@@@@@@@@@+ .#@@@@@@*\r\n"
    "          :@@@@@@@@@@@@@@@@%- +@@@@@@#\r\n"
    "          @@@@@@@@@@@@@@@@@%.+@@@@@@@@*\r\n"
    "         +@@@@@@@@@@@@@@@@@:%@@@@@@@@@@.\r\n"
    "         #@@@@@@@@@@@@@@@@+@@@@@@@@@@@@-\r\n"
    "         #@@@@..=*@@@@@@@@@@@@%+- =@@@@:\r\n"
    "         -@@@#     :=#@@@@%*-.    :@@@%\r\n"
    "          *@@@=       #@@@-       #@@@.\r\n"
    "          .@@@@#=::-+@@@@@@#=::-+@@@@#\r\n"
    "          :@@@@@@@@@@@@@@@@@@@@@@@@@@%\r\n"
    "           +@@@@@@@@@@@@@@@@@@@@@@@@#.\r\n"
    "             -+@@@@%@@@@%@@@%@@@@#-.\r\n"
    "               @@@@ %@@+.@@@:+@@@+\r\n"
    "               -*## *##=.###.=##+.\r\n"
    "\r\n"
    "          PROJECT SKULL BREAKER v3\r\n";
