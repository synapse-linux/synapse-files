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

    /* movimento della selezione: stessi bordi dei casi di paginazione.
       files_page_up_index con selected esattamente pari al passo scende a 0,
       perche' l'originale usava > e non >=: e' comportamento preesistente,
       fermato qui perche' un >= silenzioso non cambierebbe alcuno schermo. */
    expect("avanti dentro l'elenco", tui_index_next(0, 5), 1u);
    expect("avanti sull'ultimo resta", tui_index_next(4, 5), 4u);
    expect("avanti su elenco vuoto", tui_index_next(0, 0), 0u);
    expect("giu' di un passo", tui_index_down(0, 30, 10), 10u);
    expect("giu' oltre la fine si ferma", tui_index_down(25, 30, 10), 29u);
    /* bordo critico: selected + step == count. Con <= l'indice varrebbe 30 su
       un elenco di 30 elementi, cioe' fuori limite. */
    expect("giu' esattamente alla fine", tui_index_down(20, 30, 10), 29u);
    expect("giu' sull'ultimo", tui_index_down(29, 30, 10), 29u);
    expect("giu' con elenco vuoto", tui_index_down(0, 0, 10), 0u);
    expect("su' di un passo", tui_index_up(25, 10), 15u);
    expect("su' oltre l'inizio", tui_index_up(5, 10), 0u);
    expect("su' esattamente al passo", tui_index_up(10, 10), 0u);
    expect("su' dall'inizio", tui_index_up(0, 10), 0u);

    /* tui_move_index e' l'unica decisione condivisa dai due pannelli: il passo
       dei file e' 10, quello dei places e' l'altezza del corpo. I tasti che non
       muovono la selezione devono restituirla invariata. */
    expect("muovi: giu' coi file", tui_move_index(KEY_NPAGE, 0, 30, 10), 10u);
    expect("muovi: giu' coi places", tui_move_index(KEY_NPAGE, 0, 8, 4), 4u);
    expect("muovi: su' esatto", tui_move_index(KEY_PPAGE, 4, 8, 4), 0u);
    expect("muovi: fine lista", tui_move_index('G', 0, 8, 10), 7u);
    expect("muovi: fine lista vuota", tui_move_index('G', 3, 0, 10), 3u);
    expect("muovi: inizio", tui_move_index('g', 5, 8, 10), 0u);
    expect("muovi: k passo uno", tui_move_index('k', 5, 8, 10), 4u);
    expect("muovi: k a zero resta", tui_move_index('k', 0, 8, 10), 0u);
    expect("muovi: tasto estraneo invariato", tui_move_index('x', 5, 8, 10), 5u);

    /* wrapper = superficie realmente usata dai siti di chiamata. Il passo Places
       deriva dall'altezza del corpo: body_height - 2, con minimo 1. */
    expect("places: passo da altezza 12", places_move_index(KEY_NPAGE, 0, 20, 12), 10u);
    expect("places: passo da altezza 8", places_move_index(KEY_NPAGE, 0, 20, 8), 6u);
    expect("places: altezza 3 -> passo 1", places_move_index(KEY_NPAGE, 0, 20, 3), 1u);
    expect("places: altezza 2 -> passo 1", places_move_index(KEY_NPAGE, 0, 20, 2), 1u);
    expect("places: altezza 0 -> passo 1", places_move_index(KEY_NPAGE, 0, 20, 0), 1u);
    expect("places: su' di un passo pieno", places_move_index(KEY_PPAGE, 15, 20, 12), 5u);
    expect("places: su' oltre l'inizio", places_move_index(KEY_PPAGE, 3, 20, 12), 0u);
    expect("file: passo fisso 10", files_move_index(KEY_NPAGE, 0, 30), 10u);
    expect("file: passo fisso su'", files_move_index(KEY_PPAGE, 25, 30), 15u);
    expect("file: ultimo", files_move_index('G', 0, 30), 29u);

    if (failures) {
        printf("test scroll elenco: %d/%d falliti\n", failures, checks);
        return 1;
    }
    printf("test selezione e scroll elenco: %d/%d OK\n", checks, checks);
    return 0;
}
