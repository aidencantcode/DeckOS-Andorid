/* A stand-in for Valve's steam_api64.dll, shipped with the DeckOS GoldBerg test game so the game folder
 * looks like a real Steam game's: DeckOS sees "Valve Corporation" in it, and the Steam API never starts
 * ("Steam isn't running"). DeckOS's GoldBerg install swaps it for GoldBerg's dll. Not Valve's code. */
#include <windows.h>

const char deckos_standin_marker[] = "Stand-in for Valve Corporation steam_api64.dll (DeckOS GoldBerg test game)";

__declspec(dllexport) int SteamAPI_Init(void) { return deckos_standin_marker[0] == 0; }
__declspec(dllexport) void SteamAPI_Shutdown(void) {}
__declspec(dllexport) void SteamAPI_RunCallbacks(void) {}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) { (void)h; (void)reason; (void)reserved; return TRUE; }
