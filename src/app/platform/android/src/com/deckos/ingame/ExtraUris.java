// DeckOS - in-game layer
// Read access for game files handed over in an extra.
//
// {file.uri} is a content URI of DeckOS's own FileProvider. Android grants FLAG_GRANT_READ_URI_PERMISSION
// for an intent's data and its ClipData only - not for URIs in extras. Emulators that take the game in
// an extra (melonDS / WatermelonDS "uri", NetherSX2 "bootPath", Dolphin "AutoStartFile", aX360e and
// Xendroid "game_uri", EmuCoreX "GAME_PATH") then got a URI they weren't allowed to open. Putting the
// same URIs in the intent's ClipData gives them the grant (what Intent.migrateExtraStreamToClipData does
// for ACTION_SEND's EXTRA_STREAM).

package com.deckos.ingame;

import android.content.ClipData;
import android.content.ClipDescription;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;


public final class ExtraUris {
    private ExtraUris() {}

    /// adds every "content://<authority>/..." string (or string array item) of the intent's extras to its
    /// ClipData; an intent that already has ClipData is left alone
    public static void addToClipData(Intent intent, String authority) {
        if (intent == null || authority == null || intent.getClipData() != null)
            return;
        final Bundle extras = intent.getExtras();
        if (extras == null || extras.isEmpty())
            return;
        final String prefix = "content://" + authority + "/";
        ClipData clip = null;
        for (String key : extras.keySet()) {
            final Object value = extras.get(key);
            final String[] values = value instanceof String ? new String[] { (String) value }
                                  : value instanceof String[] ? (String[]) value : null;
            if (values == null)
                continue;
            for (String s : values) {
                if (s == null || !s.startsWith(prefix))
                    continue;
                final ClipData.Item item = new ClipData.Item(Uri.parse(s));
                if (clip == null)
                    clip = new ClipData(new ClipDescription("game", new String[] { ClipDescription.MIMETYPE_TEXT_URILIST }), item);
                else
                    clip.addItem(item);
            }
        }
        if (clip != null) {
            intent.setClipData(clip);
            Log.i(Session.TAG, "game file in an extra: read access granted with the intent");
        }
    }
}
