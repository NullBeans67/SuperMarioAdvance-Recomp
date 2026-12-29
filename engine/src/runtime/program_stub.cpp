// The program a player opens. Everything lives in the engine library beside it,
// so the library with the game code, made on the player's PC, always finds the
// engine by the same name, whatever this program is called.
extern "C" int gbarecomp_program_main(int argc, char** argv);
int main(int argc, char** argv) { return gbarecomp_program_main(argc, argv); }
