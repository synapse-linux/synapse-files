/* SPDX-License-Identifier: MIT */
/* Copertura della mappatura nome-directory -> colore.

   dir_color_for_name confronta nomi di directory reali: sono dati, non
   presentazione, e quindi devono restare locale-neutrali. L'allineamento en_US
   del ramo accettato aveva sostituito gli operandi "Immagini" e "Documenti" con
   la duplicazione dell'operando inglese, percio' il confronto diventava morto
   ("Pictures" == "Pictures") e le directory XDG in italiano perdevano il colore
   senza alcun errore di compilazione.

   Questo test ferma proprio quella classe: un operando duplicato e' innocuo per
   il compilatore e devastante per il comportamento. */
#include "tui.c"

#include <stdio.h>

static int failures;
static int checks;

static void expect_name(const char *name, tui_color_pair want) {
    tui_color_pair got = dir_color_for_name(name);
    checks++;
    if (got != want) {
        failures++;
        printf("  FAIL \"%s\": ottenuto %d, atteso %d\n", name, (int)got, (int)want);
    }
}

int main(void) {
    /* variante inglese e variante XDG italiana: stessa decisione */
    expect_name("Pictures", TUI_COLOR_IMAGE);
    expect_name("Immagini", TUI_COLOR_IMAGE);
    expect_name("Music", TUI_COLOR_AUDIO);
    expect_name("Musica", TUI_COLOR_AUDIO);
    expect_name("Videos", TUI_COLOR_VIDEO);
    expect_name("Video", TUI_COLOR_VIDEO);
    expect_name("Documents", TUI_COLOR_DOCUMENT);
    expect_name("Documenti", TUI_COLOR_DOCUMENT);
    expect_name("Downloads", TUI_COLOR_EXECUTABLE);
    expect_name("Download", TUI_COLOR_EXECUTABLE);

    /* il confronto sui nomi utente e' case-insensitive */
    expect_name("pictures", TUI_COLOR_IMAGE);
    expect_name("IMMAGINI", TUI_COLOR_IMAGE);
    expect_name("documenti", TUI_COLOR_DOCUMENT);

    /* i nomi di file puntino sono confrontati esatti: non vanno in minuscolo */
    expect_name(".config", TUI_COLOR_CONFIG);
    expect_name(".CONFIG", TUI_COLOR_FOLDER);
    expect_name(".git", TUI_COLOR_CODE);
    expect_name(".GIT", TUI_COLOR_FOLDER);
    expect_name("src", TUI_COLOR_CODE);
    expect_name("SRC", TUI_COLOR_CODE);

    /* tutto il resto resta una directory normale */
    expect_name("Notes", TUI_COLOR_FOLDER);
    expect_name("", TUI_COLOR_FOLDER);
    expect_name("Documentation", TUI_COLOR_FOLDER);

    if (failures) {
        printf("test colori directory: %d/%d fallite\n", failures, checks);
        return 1;
    }
    printf("test colori directory: %d/%d OK\n", checks, checks);
    return 0;
}
