/* DeckOS GoldBerg test game - a tiny number-guessing game with one Steam achievement.
 *
 * Its only job is to check, end to end, that DeckOS's GoldBerg install works: it loads the
 * steam_api64.dll next to it (as a real Steam game does), starts the Steam API, and when you win it
 * unlocks ACH_WIN_ONE_GAME - the achievement of Steam's own sample game Spacewar (app id 480), so
 * DeckOS can take the achievement list from Steam like for any game.
 *
 *   DeckTestGame.exe          play: guess the number from 1 to 10 (three tries)
 *   DeckTestGame.exe --auto   play by itself and win (for automated tests); exit code 0 = unlocked
 *   ... --ach NAME            unlock NAME instead (with another app id in steam_appid.txt, e.g. a real
 *                             game's, to test DeckOS taking the list from Steam's public page)
 *
 * With Valve's dll (or DeckOS's stand-in) the Steam API doesn't start and nothing is unlocked; with
 * GoldBerg installed by DeckOS the unlock lands in steam_saves/480/achievements.json.
 * Build: tools/goldberg-testgame/build.ps1. No Steamworks SDK needed (flat API through GetProcAddress).
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

typedef int (__cdecl *Init_t)(void);           /* steam_bool SteamAPI_Init() */
typedef void (__cdecl *Void_t)(void);           /* SteamAPI_RunCallbacks / SteamAPI_Shutdown */
typedef void *(__cdecl *Stats_t)(void);         /* SteamAPI_SteamUserStats_v0xx() */
typedef int (__cdecl *StatsCall_t)(void *);     /* RequestCurrentStats / StoreStats */
typedef int (__cdecl *SetAch_t)(void *, const char *);
typedef int (__cdecl *GetAch_t)(void *, const char *, int *);

static const char *ACH = "ACH_WIN_ONE_GAME";  /* --ach NAME: another one (to test with a real game's app id) */

static FARPROC sym(HMODULE dll, const char *name)
{
    FARPROC p = GetProcAddress(dll, name);
    if (!p)
        printf("  (the dll has no %s)\n", name);
    return p;
}

static int play(int automatic)
{
    int secret, guess = 0, tries;
    srand((unsigned)time(NULL));
    secret = 1 + rand() % 10;
    printf("\nI picked a number from 1 to 10. You have three tries.\n");
    for (tries = 1; tries <= 3; tries++) {
        if (automatic) {
            guess = secret; /* the robot always knows */
            printf("Try %d: %d\n", tries, guess);
        } else {
            char line[32];
            printf("Try %d: ", tries);
            fflush(stdout);
            if (!fgets(line, sizeof line, stdin))
                return 0;
            guess = atoi(line);
        }
        if (guess == secret) {
            printf("Right! You win.\n");
            return 1;
        }
        printf(guess < secret ? "Higher.\n" : "Lower.\n");
    }
    printf("Out of tries - it was %d.\n", secret);
    return 0;
}

int main(int argc, char **argv)
{
    int automatic = 0;
    char path[MAX_PATH];
    char *slash;
    HMODULE dll;
    Init_t init;
    Stats_t stats_fn = NULL;
    void *stats = NULL;
    int steam = 0, won, achieved = 0;
    const char *versions[] = { "SteamAPI_SteamUserStats_v013", "SteamAPI_SteamUserStats_v012", "SteamAPI_SteamUserStats_v011" };
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--auto") == 0) automatic = 1;
        else if (strcmp(argv[i], "--ach") == 0 && i + 1 < argc) ACH = argv[++i];
    }
    printf("DeckOS Test Game - one achievement: %s (\"Winner\")\n", ACH);

    GetModuleFileNameA(NULL, path, MAX_PATH);
    slash = strrchr(path, '\\');
    if (slash) slash[1] = '\0';
    strcat(path, "steam_api64.dll");
    dll = LoadLibraryA(path);
    if (!dll) {
        printf("No steam_api64.dll next to the game (error %lu).\n", GetLastError());
        return 3;
    }

    init = (Init_t)sym(dll, "SteamAPI_Init");
    if (init && init()) {
        for (i = 0; i < 3 && !stats_fn; i++)
            stats_fn = (Stats_t)GetProcAddress(dll, versions[i]);
        stats = stats_fn ? stats_fn() : NULL;
        steam = stats != NULL;
    }
    printf(steam ? "Steam API: started.\n" : "Steam API: not started (Steam isn't running) - no achievements this time.\n");

    if (steam) {
        StatsCall_t request = (StatsCall_t)GetProcAddress(dll, "SteamAPI_ISteamUserStats_RequestCurrentStats");
        GetAch_t get = (GetAch_t)sym(dll, "SteamAPI_ISteamUserStats_GetAchievement");
        if (request) request(stats);
        if (get && get(stats, ACH, &achieved) && achieved)
            printf("You already have \"Winner\".\n");
        achieved = 0;
    }

    won = play(automatic);

    if (won && steam) {
        SetAch_t set = (SetAch_t)sym(dll, "SteamAPI_ISteamUserStats_SetAchievement");
        StatsCall_t store = (StatsCall_t)sym(dll, "SteamAPI_ISteamUserStats_StoreStats");
        GetAch_t get = (GetAch_t)sym(dll, "SteamAPI_ISteamUserStats_GetAchievement");
        Void_t run = (Void_t)GetProcAddress(dll, "SteamAPI_RunCallbacks");
        int set_ok = set ? set(stats, ACH) : 0;
        int store_ok = store ? store(stats) : 0;
        if (run) run();
        if (get) get(stats, ACH, &achieved);
        printf("SetAchievement: %s, StoreStats: %s\n", set_ok ? "ok" : "refused", store_ok ? "ok" : "refused");
        printf(achieved ? "*** Achievement unlocked: Winner ***\n" : "The achievement didn't unlock.\n");
    }

    {
        Void_t shutdown = (Void_t)GetProcAddress(dll, "SteamAPI_Shutdown");
        if (steam && shutdown) shutdown();
    }
    if (!automatic) {
        printf("\nPress Enter to quit.");
        fflush(stdout);
        getchar();
    }
    return won && achieved ? 0 : (won ? 2 : 1);
}
