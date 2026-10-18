/* SPDX-License-Identifier: MIT */
/* Copertura della decisione di scroll dell'elenco file.

   files_scroll_for era annidata in draw_files: due clamping consecutivi che
   mutavano state->scroll. E' una decisione pura, e i suoi casi di bordo non
   sono tutti osservabili dai flussi del terminale: un off-by-one sul bordo
   inferiore emerge solo con elenchi lunghi e selezione vicina alla fine, mentre
   il caso "finestra piu' grande del contenuto" non cambia nulla in schermo ma
   corrompe lo scroll come valore. */
#include "tui.c"

#include <stdio.h>

static int failures;
static int checks;

static void expect(const char *what, size_t got, size_t want) {
    checks++;
    if (got != want) {
        failures++;
        printf("  FAIL %s: ottenuto %zu, atteso %zu\n", what, got, want);
    }
}

int main(void) {
    /* la selezione dentro la finestra non muove lo scroll */
    expect("dentro la finestra", files_scroll_for(4, 0, 10), 0u);
    expect("bordo inferiore dentro", files_scroll_for(9, 0, 10), 0u);

    /* sotto: lo scroll segue la selezione in alto */
    expect("sopra il bordo superiore", files_scroll_for(0, 5, 10), 0u);
    expect("sopra il bordo superiore (2)", files_scroll_for(3, 9, 10), 3u);

    /* oltre: la selezione finisce ultima riga visibile, non fuori */
    expect("sotto il bordo inferiore", files_scroll_for(10, 0, 10), 1u);
    expect("molto sotto", files_scroll_for(25, 0, 10), 16u);
    expect("ultimo elemento di 30", files_scroll_for(29, 0, 10), 20u);

    /* Il secondo clamp non puo' scattare dopo che il primo ha posto
     * scroll = selected: perche' scatti servirebbe selected >= selected + visible,
     * cioe' visible <= 0, e draw_files esce prima con visible <= 0. E' una
     * proprieta' del pairing, non ovvia: invertire i due rami la viola. */
    expect("solo il primo clamp scatta", files_scroll_for(12, 20, 10), 12u);
    expect("primo clamp con scroll lontano", files_scroll_for(5, 100, 10), 5u);

    /* finestra da una riga: passo minimo, nessun underflow */
    expect("finestra da 1 riga", files_scroll_for(5, 0, 1), 5u);
    expect("finestra da 2 righe", files_scroll_for(5, 0, 2), 4u);

    /* selezione 0 con scroll 0 e' un punto fisso: non deve arretrare */
    expect("punto fisso all'inizio", files_scroll_for(0, 0, 10), 0u);

    if (failures) {
        printf("test scroll elenco: %d/%d falliti\n", failures, checks);
        return 1;
    }
    printf("test scroll elenco: %d/%d OK\n", checks, checks);
    return 0;
}
