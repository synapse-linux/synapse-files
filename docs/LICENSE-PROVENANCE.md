# Licenza e provenienza — synapse-files

Stato: **MIT** dal 2026-10-17, per decisione dell'owner.
Prima: `GPL-3.0-or-later` (testo `LICENSE` + 9 marcatori SPDX), individuata come
errore introdotto da un agente e non una scelta dell'owner.

## Autorizzazione

L'owner ha dichiarato che il proprio software è distribuito sotto licenza MIT e
che i marcatori GPL sono stati un errore di un agente. La presente migrazione
attua quella dichiarazione. Nessun'altra licenza è stata scelta o implicata.

## Verifica di autorità e provenienza (eseguita prima di cambiare i file)

| Controllo | Metodo | Esito |
|---|---|---|
| Autorità a riclassificare | `git log` autore+committer | 9 commit, tutti `Mario Giustiniani <mariogiustiniani@gmail.com>`. Nessun altro contributore. |
| Codice di terzi vendored | ricerca directory `vendor`/`third_party`/`bundled`/`external` | assenti |
| Dichiarazioni di copyright altrui | ricerca `Copyright`/`SPDX-FileCopyrightText` nei sorgenti | nessuna |
| Marcatori con licenza diversa | scansione `SPDX-License-Identifier` su tutti i file tracciati | solo `GPL-3.0-or-later` (9 file), nessun altro valore |
| Codice morto / eredità non dichiarata | build `-Wall -Werror` | nessun simbolo statico inutilizzato (il compilatore lo vieta) |

Il materiale è quindi opera dell'owner e la riclassificazione non tocca codice
derivato da terzi.

## Cosa è cambiato

- `LICENSE`: sostituito con il testo MIT canonico del progetto, digest
  `f83d3e90e0ee9f98f04a46a0dd0cf4aae4846a61f145d1ffbc4501b8ab2a1dda`,
  identico al reference già accettato e richiesto dal gate di licenza del
  compositore. Intestatario: `Synapse Linux contributors`.
- 9 file: marcatore `GPL-3.0-or-later` → `MIT`.
- 5 file in `src/` che **non avevano alcun marcatore**: aggiunto
  `SPDX-License-Identifier: MIT`. Copertura ora 14/14 sui file che supportano
  commenti.

## Effetto della riorganizzazione a livelli

Dopo questa migrazione il sorgente è stato suddiviso in `core/`, `cli/` e
`tui/`. I file marcati qui sopra sono gli stessi, spostati: la suddivisione
non ha modificato alcun corpo di funzione e non ha cambiato la licenza.

I file nuovi creati da quella suddivisione (`core/files_core.c`,
`core/files_core.h`, `cli/main.c`, `tui/tui.h`, `tui/tui.c`) recano il
marcatore MIT, perché la decisione di progetto per questo repository è MIT.
La copertura sui file che supportano commenti è ora 18/18.

## Licenze che restano di terzi e non sono toccate

La licenza MIT si applica al solo sorgente first-party di questo repository.
Le dipendenze conservano la propria licenza, che non è sostituita né implicata:

- `libsynapse-corè — MIT (primo partito, repo separato)
- `libarchivè — BSD-2-Clause (runtime)
- `ncursesw` — MIT-like
- Qt 6 (`qt6-basè, `qt6-declarativè) — LGPLv3 / GPLv3 doppia, usata via
  linking dinamico per la GUI
- `glibc`, `gcc`, strumenti di build — proprie licenze

Nessun marchio, nome o materiale di terzi è stato incorporato.

## Limiti di questa record

- Le commit non sono firmate (`git log --format=%G?` → `N`): l'identità d'autore
  risulta dai metadati Git, non da una firma verificata.
- L'assenza di codice copiato è supportata dai controlli sopra, che sono
  statici; non è una garanzia formale su tutto lo storico.
- La migrazione **non** è stata applicata automaticamente agli altri repository:
  i fork con licenza propria (Hyprland, Quickshell) e i repository che contengono
  codice di terzi con licenze effettive non sono relicenziabili e restano
  invariati.
