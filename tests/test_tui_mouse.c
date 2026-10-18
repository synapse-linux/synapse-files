/* SPDX-License-Identifier: MIT */
/* Copertura della decisione geometrica del mouse del TUI.

   Un terminale a disposizione dei test non recapita eventi KEY_MOUSE: e' stato
   verificato sperimentalmente, quindi una rete di flussi pty non puo' osservare
   il comportamento del mouse. La geometria e' stata separata dai gestori che
   toccano lo schermo per poterla affermare qui, senza terminale.

   Il caso "rotellina sopra l'elenco dei file" e' una regressione reale: una
   riduzione da in_places a places_available durante la decomposizione di
   run_tui avrebbe spostato la selezione dei Luoghi mentre si ruotava sopra i
   file, e nessun flusso pty l'avrebbe vista. */
#include "tui.c"

#include <stdio.h>
#include <string.h>

static int failures;
static int checks;

static void expect_int(const char *what, int got, int want) {
    checks++;
    if (got != want) {
        failures++;
        printf("  FAIL %s: ottenuto %d, atteso %d\n", what, got, want);
    }
}

static void expect_size(const char *what, size_t got, size_t want) {
    checks++;
    if (got != want) {
        failures++;
        printf("  FAIL %s: ottenuto %zu, atteso %zu\n", what, got, want);
    }
}

static tui_layout layout_with(int available, int places_w, int files_w) {
    tui_layout l;
    l.body_height = 20;
    l.places_width = places_w;
    l.preview_width = 30;
    l.files_width = files_w;
    l.places_available = available;
    return l;
}

int main(void) {
    /* 1: bordi esatti delle regioni quando il pannello Luoghi esiste */
    tui_layout l = layout_with(1, 24, 46);
    expect_int("x=0 con Luoghi", tui_mouse_region(0, &l), TUI_REGION_PLACES);
    expect_int("x=23 ultimo pixel Luoghi", tui_mouse_region(23, &l), TUI_REGION_PLACES);
    expect_int("x=24 primo pixel file", tui_mouse_region(24, &l), TUI_REGION_FILES);
    expect_int("x=69 ultimo pixel file", tui_mouse_region(69, &l), TUI_REGION_FILES);
    expect_int("x=70 oltre i file", tui_mouse_region(70, &l), TUI_REGION_NONE);
    expect_int("x negativo", tui_mouse_region(-1, &l), TUI_REGION_NONE);

    /* 2: senza pannello Luoghi la colonna 0 appartiene ai file, perche' la
     * larghezza dei Luoghi e' zero e la prima condizione non puo' scattare */
    tui_layout none = layout_with(0, 0, 46);
    expect_int("x=0 senza Luoghi", tui_mouse_region(0, &none), TUI_REGION_FILES);
    expect_int("x=46 senza Luoghi", tui_mouse_region(46, &none), TUI_REGION_NONE);

    /* 3: riga indicizzata: la riga 0 e' l'intestazione, quindi i contenuti
     * partono da y=1 e lo scroll sposta la finestra */
    expect_size("y=1 scroll=0", tui_row_index(0, 1, 35), 0u);
    expect_size("y=5 scroll=0", tui_row_index(0, 5, 35), 4u);
    expect_size("y=3 scroll=10", tui_row_index(10, 3, 35), 12u);
    expect_size("y=0 intestazione", tui_row_index(0, 0, 35), (size_t)-1);
    expect_size("y oltre il conteggio", tui_row_index(0, 99, 35), (size_t)-1);
    expect_size("lista vuota", tui_row_index(0, 1, 0), (size_t)-1);

    /* 4: regressione. La rotellina deve seguire la coordinata x, non
     * l'esistenza del pannello: qui i Luoghi esistono, ma il puntatore e'
     * sull'elenco dei file, quindi deve muoversi la selezione dei file. */
    browser state;
    memset(&state, 0, sizeof(state));
    state.focus = TUI_FOCUS_FILES;
    state.selected = 5;
    state.place_selected = 2;
    state.place_count = 10;
    state.directory.count = 20;
    tui_mouse_wheel(1, tui_mouse_region(40, &l) == TUI_REGION_PLACES, &l, &state);
    expect_size("ruota sui file: selezione file", state.selected, 4u);
    expect_size("ruota sui file: Luoghi intoccati", state.place_selected, 2u);

    memset(&state, 0, sizeof(state));
    state.focus = TUI_FOCUS_FILES;
    state.selected = 5;
    state.place_selected = 2;
    state.place_count = 10;
    state.directory.count = 20;
    tui_mouse_wheel(1, tui_mouse_region(5, &l) == TUI_REGION_PLACES, &l, &state);
    expect_size("ruota sui Luoghi: selezione Luoghi", state.place_selected, 1u);
    expect_size("ruota sui Luoghi: file intoccati", state.selected, 5u);

    /* 5: fondo lista: la rotellina non deve andare oltre l'ultima voce */
    memset(&state, 0, sizeof(state));
    state.place_count = 10;
    state.place_selected = 9;
    state.directory.count = 20;
    tui_mouse_wheel(0, 1, &l, &state);
    expect_size("Luoghi all'ultimo indice", state.place_selected, 9u);
    memset(&state, 0, sizeof(state));
    state.selected = 0;
    state.place_count = 10;
    state.directory.count = 20;
    tui_mouse_wheel(1, 0, &l, &state);
    expect_size("file al primo indice", state.selected, 0u);

    if (failures) {
        printf("test mouse TUI: %d/%d falliti\n", failures, checks);
        return 1;
    }
    printf("test mouse TUI: %d/%d OK\n", checks, checks);
    return 0;
}
