# Changelog

## 0.2.0-alpha.20 (global typography alignment)

- Request the global Fontconfig `monospace` family for the complete Qt Quick application before QML loads, so plain text, controls, dialogs and popups follow one desktop typography preference.
- Preserve application-specific sizes, weights and explicit technical monospace fields while keeping color-theme v3 palette-only.
- Keep Semantic Icons and Symbols Nerd Font Mono glyph fallback independent from the primary text family.

## 0.2.0-alpha.19 (complete workspace controls in progress)

- Close the remaining view-presentation gap with per-pane kind grouping, compact/comfortable/spacious density, and bounded 48/64/80 px thumbnail sizing. All three settings use typed allowlists, preserve host-private identity, and persist in the owner-only workspace layout.
- Add bounded `synapse.files.places/v2` network-share discovery for already-mounted NFS, CIFS/SMB, SSHFS and WebDAV filesystems. The C11 mountinfo parser caps lines and results, decodes only defined escapes, deduplicates and sorts paths, and exposes no credentials or mount/eject API.
- Keep MTP, camera, cloud, GVfs aggregation and removable-device entries excluded and deferred; Places v2 touches no remote mount while enumerating mountinfo.
- Add managed application-local shortcut customization over 21 reviewed semantic actions. Users select only standard, alternate or disabled choices; conflicts, unknown actions and arbitrary sequences fail closed, and owner-only state persists the result.
- Keep QML free of filesystem paths, commands and argv; shortcut choices invoke only fixed in-process actions and command-palette display labels follow the validated host mapping.
- Add C parser tests plus Qt regressions for typed Places v2, hostile settings, grouping roles, persistence, shortcut conflicts and reset behavior.

## 0.2.0-alpha.18 (Tree spatial correction accepted in scope)

- Record physical rejection of Alpha 17's remaining delayed Tree shift: the complete ancestry appeared after the visible window, the current-row binding recentred the view, and disclosure of a non-current directory navigated/rebased instead of expanding in place.
- Delay workspace mapping until the active pane's complete initial structural generation is ready, so the first visible Tree frame already contains its connected hierarchy and current node.
- Replace projection-wide Tree resets with bounded path-keyed row insertion/removal and typed data changes; changed and unchanged refreshes preserve persistent ListView rows and viewport identity.
- Remove projection-driven current-index binding and emit a row-only reveal request exclusively after explicit navigation, never after manual or watched refresh.
- Retain one stable Tree root while navigation remains inside its bounded 12-level scope; rebase only when leaving that scope or exceeding the depth cap.
- Make plus/minus disclosure explicit: a sibling directory loads bounded children and expands in place without changing the canonical current directory, while collapsed branches stay collapsed across refresh.
- Bound host-private expanded-branch state to 32 directories and 8,192 cached records; QML continues to receive no canonical node paths.
- Add regressions for structurally complete initial readiness, in-place sibling expansion, collapse preservation, zero model resets on changed refresh, no refresh reveal request, and stable root across deeper navigation.

## 0.2.0-alpha.17 (aligned tabs and atomic structural refresh in progress)

- Record scoped physical acceptance of Alpha 16's compact current-node highlight, while rejecting misaligned pill-like workspace tabs and reporting unexplained refresh defects.
- Bottom-align every fixed-height tab in one clipped strip, square its attached lower edge, use a clear active underline and neutral separators, and keep responsive labels and controls bounded.
- Reproduce Tree refresh as five visible projection publications per refresh: one empty/synthetic reset followed by four independently completing ancestor columns.
- Load every bounded Tree/Miller column into a revision-owned pending snapshot and publish the complete validated generation once; stale or failed generations never replace the last complete projection.
- Correct root-directory item construction from `//name` to normalized `/name`, allowing the root ancestor column to participate in the same exact listing contract.
- Avoid model resets when a completed Tree/Miller generation is byte-for-field equivalent, preserving stable scroll and delegate state during no-op/manual refresh.
- Add regression coverage for exactly one complete projection notification, zero model resets on unchanged refresh and fail-closed preservation after a column contract error.

## 0.2.0-alpha.16 (compact Tree current-node indicator in progress)

- Record scoped physical acceptance that Alpha 15 Tree branching and file leaves work, while rejecting the persistent current-folder highlight across the full row as visually confusing.
- Keep each Tree delegate transparent and constrain current-folder accent fill/border to a bounded capsule around the expansion node, semantic folder icon and visible label.
- Constrain hover presentation to the same compact node capsule so hierarchy rails and unused row space remain visually neutral.
- Preserve Alpha 15 branch geometry, directory and file projection, fixed-argv file activation, responsive clipping and private path roles.

## 0.2.0-alpha.15 (complete Tree projection in progress)

- Record physical Alpha 14 feedback that Tree branch rails disappear in some sibling/descendant arrangements and that the main Tree view shows only folders.
- Correct descendant guide masks to retain the parent-level rail when an expanded branch has later siblings; add an explicit typed outgoing stem only when a visible child row follows.
- Keep the current ancestry connected when a hidden, truncated or still-loading parent listing omits the selected directory by synthesizing only the already validated host-private path-chain node.
- Include bounded typed file leaves in Tree with their semantic icons, no expansion control, a complete connector to the icon and direct host-owned fixed-argv opening on activation.
- Preserve directory-only expansion/navigation, private paths, depth/item caps and the view-specific empty-state correction.

## 0.2.0-alpha.14 (physically superseded)

- Correct the Tree row hit area's invalid `anchors.left` binding from the Image object to its typed left anchor line.
- Reject the incompatible source form in tests and require live Tree startup without `Unable to assign` QML diagnostics before physical review.

## 0.2.0-alpha.13 (live-postflight superseded)

- Record the physical Alpha 12 defect that an empty folder's generic icon and message overlay Tree and Miller structural content.
- Restrict the generic empty-folder state to Grid, List, Details and Columns using each active view's own item count; Tree and Miller remain authoritative even when the current directory has no direct children.
- Clip the empty state to the pane content host so compact tiling or vertical splits cannot paint it over the navigation/view toolbar.
- Keep the Details placeholder below its persistent column header and add six-view empty-folder screenshot and source-contract regressions.

## 0.2.0-alpha.12 (physically superseded)

- Record scoped physical feedback that Alpha 11's richer Details columns are much better, while rejecting an arbitrary fixed field set and Folder Occupation as a separate view.
- Replace the seventh view with a bounded Details field chooser; Name remains mandatory and ten reviewed optional fields can be shown or hidden without accepting arbitrary IDs.
- Persist the selected field set in owner-only atomic `synapse.files.workspace-state/v1`; reject unknown, duplicate, missing-Name and excessive stored selections.
- Keep a stable semantic column order while making visibility user-controlled and resettable to the standard Name, Type, logical size, allocated size and modified set.
- Integrate Folder Occupation and recursive Contents as opt-in Details fields. The existing C11 scan runs only when Details plus either field is active and cancels on disable, navigation or view change.
- Reconcile recursive allocation, logical size, proportional share and descendant counts into the host-owned item model by private path; QML receives only typed display roles and no canonical path.
- Preserve the bounded occupation CLI contract and all symlink, mount, hard-link, entry, depth, deadline and partial-result safeguards.

## 0.2.0-alpha.11 (physically superseded)

- Record physical rejection of Alpha 10's flat pseudo-tree, intrusive Miller arrows, sparse Details table and view-agnostic drop target.
- Replace the pseudo-tree with a host-owned connected directory hierarchy using explicit expanded/collapsed nodes, branch guides and plus/minus controls; paths remain private.
- Remove Miller navigation arrows in favor of a restrained selected-branch rail.
- Give Details a horizontally reachable typed table for logical/allocated size, type, modification time, permissions, numeric owner, hard-link count and inode.
- Stop drag handlers from moving delegates, disable drag sources outside Grid/List and disable pane drops outside Grid/List so view-specific interaction remains stable.
- Add Folder Occupation as a seventh typed view: a cancellable C scanner compares logical and allocated bytes, deduplicates hard-linked extents, stays on one device, never follows symlinks, and projects proportional per-child bars with explicit partial status.

## 0.2.0-alpha.10 (advanced integration in progress)

- Replace the workspace's immutable read-only panes with the same guarded plan/apply backend used by the legacy GUI.
- Synchronize a bounded host-only clipboard across panes so copy and move can target the active pane without exposing paths or payloads to QML.
- Restore create, rename, copy, cut, paste, Trash and batch-rename presentation in the physically accepted responsive template.
- Retain the operation-owning pane throughout asynchronous planning and confirmation; reject tab, split and pane structural changes while an operation is pending.
- Add cross-pane mutation tests and keep the standalone read-only backend regression for callers that deliberately request it.
- Add typed Grid, List, Details, vertical Columns, selected-branch Tree and horizontally cascading Miller Columns projections to each pane.
- Keep Miller paths private in C++; QML receives only bounded column titles, item models and loading state, while selection/navigation/open calls use column and row indexes.
- Persist all six exact view enums and add deterministic per-view software screenshot and backend traversal coverage.
- Promote the bounded streaming probe into `synapse.files.search/v1`: fuzzy metadata search with type/extension filters, deterministic ranking, result/entry/depth/deadline caps, same-device traversal and no symlink following.
- Add a cancellable recursive-search surface that exposes typed results but keeps executable selection and fixed argv in the host; retain `streaming`/`index` as the only provider enums.
- Add a searchable/pinnable first-party context action surface over opaque host action IDs; no action ID, third-party handler or argv enters QML.
- Add opaque UUID drag tokens for guarded intra-workspace copy/move planning. QML receives no source paths, and invalid/stale tokens fail closed.
- Add fixed-argv preference for the independently released format-neutral `synapse-files-index` provider; accept only exact provider `index`, then fall back automatically to bounded streaming on absence, failure, timeout, malformed data or unsupported identity.
- Validate integration against `synapse-files-index` commit `1282d60868c02656a016e89003ed2f143f40dd7e`; QML receives only the existing typed search model and provider enum.
- Add bounded `synapse.files.workspace-state/v1` persistence for Quick Access groups, recent locations and up to eight closed tabs; writes are owner-only atomic replacements and hostile/symlinked state fails closed.
- Add Quick Access group creation/removal/navigation, recent navigation and closed-tab reopening without exposing stored paths as model roles.
- Add one current-directory plus parent `QFileSystemWatcher` per pane, 120 ms debounce and parent-assisted recovery when the current directory disappears/reappears.
- Add exact `synapse.files.directory-summary/v1` and responsive folder inspector counts/size; summaries inspect at most 4,096 immediate entries without following symlinks.
- Add shader-free image fit/zoom/pan controls to wide and compact inspector presentations under the existing decode bounds.
- Expose archive create, inspect and extract through the existing guarded C authority; QML receives at most 256 validated member display rows while the host validates all contract entries and unsafe counts.
- Expose permanent delete only through an exact destructive `DELETE N` plan and retained backend token.
- Add a bounded 32-entry in-memory undo/redo journal for verified rename, same-parent move and Trash operations. Undo and redo reconstruct fresh C plans and require the ordinary destructive confirmation; non-reversible create/copy/archive/extract/delete actions are not journaled.
- Parse and retain exact Trash IDs privately so restore-based undo never exposes IDs or paths to QML.
- Align first-party Synapse Files source and SPDX metadata to the owner-selected MIT license, with an explicit provenance record and separate libsynapse-core/Semantic Icons compatibility gates.
- Make CLI/TUI prose deterministic en_US, including archive/plan errors, Places, Inspector, help, prompts and confirmations; machine JSON remains byte-identical across locales.
- Bypass Qt's locale-sensitive command-line help translation with an early deterministic en_US help/version contract while leaving GUI locale selection under the managed LocalizationManager.
- Add source-wide MIT and cross-locale CLI/help regression gates.
- Keep this candidate source-only while final analyzers/reproducibility/target gates and full physical functional acceptance remain open.

## 0.2.0-alpha.9 (physical template correction)

- Record scoped physical acceptance that the application-local multilingual menu is gone; retain managed session localization without a visible selector.
- Remove the isolated hidden-files buttons from both graphical templates. Hidden visibility remains available through the standard always-reachable More menu and the bounded application-local command palette.
- Keep the guarded review window tiled. Preview tooling must not change compositor layout merely to enlarge a candidate window.
- Add static presentation gates that reject reintroduction of a standalone `hiddenButton` or width-gated removal of the owning More menus.
- Isolate the QML disk cache in GUI tests so cached resources from an earlier candidate cannot mask the QML currently embedded in the binary; More-menu screenshots now open through root-owned methods.

## 0.2.0-alpha.8 (theme-authority correction)

- Record exact target A/B evidence that disproved the initial startup-race classification: the guarded service replaced the owner's `XDG_STATE_HOME` with an empty private directory, causing `synapse-theme` to select `tokyo-night` instead of the owner-authoritative `matte-black` state.
- Require guarded launchers to preserve the real owner state directory read-only; an empty staged state directory is not a valid isolation substitute for a stateful typed provider.
- Retain defense in depth by installing file and directory watches before unconditionally scheduling one bounded provider reload. A genuine change between the initial query and watch installation cannot remain stale.
- Add a deterministic regression test that changes the provider payload between initial reload and watch setup and requires convergence without another filesystem event.

## 0.2.0-alpha.7 (guarded review stopped)

- Record Alpha 6 as physically rejected for template/theme presentation and an unrequested in-application language control; visibility of advanced features is not whole-candidate acceptance.
- Remove every visible locale selector. Files now follows the session/managed startup locale while retaining locale-neutral contracts and complete catalogs.
- Bind the complete Qt Quick Controls palette, including overflow menus, menu text, highlights, placeholders and tooltips, to the validated `synapse.theme.current/v3` projection.
- Remove the remaining fixed active-tab text color and add dark/light menu screenshot gates for both graphical roots.
- Fix Go To completion and command-palette activation so synchronous model refreshes cannot invalidate delegate contexts before their popups close.
- Emit only the validated bounded theme ID/status in diagnostics so guarded target review can prove the exact provider state without exposing raw JSON or paths.

## 0.2.0-alpha.6 (physically rejected)

- Combine the qualified compact/regular/wide layouts with the physically selected Semantic Icons `soft` set.
- Replace `QIcon::fromTheme`, host-drawn fallback shapes and every Unicode QML toolbar glyph with 43 pinned first-party semantic assets and 59 exact aliases.
- Add 30 action roles covering navigation, search, Go To, command palette, views, Places, Preview, hidden files, guarded operations, tabs, split panes and layout persistence.
- Consume only generated index SHA-256 `5a1b618951382fbb2b75ace355979a106aef736270b1d88c4f28d4cc201e3c62`; reject unknown, missing, symlinked, malformed or hash-mismatched packs.
- Keep semantic identity independent from Synapse themes while preserving the accepted typed palette and border coherence.
- Retain the full advanced stack: tabs/split panes, saved layouts, batch rename, Go To, application-local palette, guarded archives, bounded previews and streaming search baseline.
- Keep package/public distribution blocked until Semantic Icons receives an explicit compatible license.

## 0.2.0-alpha.5 (offline responsive source)

- Add explicit compact (`560–759`), regular, and wide GUI layout modes.
- Keep Places and Preview reachable through bounded popups when their persistent columns collapse.
- Stack split workspace panes vertically when horizontal space is insufficient.
- Move hidden toolbar and tab actions into reviewed local overflow menus rather than clipping them.
- Bound Go To, command palette, mutation dialogs, grid cells, search fields, and test windows to available geometry.
- Add deterministic software-rendered screenshot coverage at `560×420`, `640×480`, `900×600`, and `1280×720` for both GUI modes.
- Keep the physically accepted theme, ThemePicker, and native-Lua border behavior unchanged.

## 0.2.0-alpha.4 (unreleased)

- Replace the fixed navy Qt Quick palette with a bounded typed projection of the
  first-party `synapse.theme.current/v3` contract.
- Validate the exact provider schema, stable theme ID and eight `#RRGGBB` fields;
  reject oversized output, timeouts, invalid colors and unknown majors while
  retaining the last valid palette or deterministic startup fallback.
- Invoke only an absolute validated `synapse-theme` executable through fixed
  direct argv; QML receives typed colors but no executable, path, prose or JSON.
- Watch the owner theme configuration for atomic changes and re-query through a
  120 ms debounce without allowing QML to construct provider requests.
- Propagate dark and light theme colors through the legacy browser, read-only
  panes, dialogs, Go To and application-local palette; recolor bounded fallback
  icons from an atomic host palette snapshot and revision their cache keys.
- Correct Qt standard-key bindings to use `Shortcut.sequences`, removing the two
  runtime warnings found during the rejected Alpha 3 physical preview.
- Add hostile-provider, output/time bounds, fallback, dark/light software-rendered
  screenshot and no-hardcoded-QML-palette tests.

## bounded-search-probe 0.1.0 (unreleased, uninstalled)

- Add a C11 symlink-safe streaming metadata probe with explicit entry, result,
  depth and monotonic-deadline bounds.
- Add deterministic synthetic small/medium/large fixtures and seven-run
  aggregation without storing result paths or creating an index.
- Validate exact result-cap 64, entry-cap 500 and 1 ms cancellation behavior.
- Record a 65,792-entry warm-cache p95 of 56,789 µs and peak process-local RSS of
  2,104 KiB; keep indexing deferred pending physical cold-cache and privacy gates.
- Reject the initial inherited `getrusage` RSS method and use post-exec
  `/proc/self/status` `VmHWM` instead.

## 0.2.0-alpha.3

- Add the bounded C11 `complete` contract for absolute directory prefixes, with
  a 4,096-entry scan ceiling, 1–128 result cap, deterministic byte ordering and
  exact locale-neutral JSON.
- Add one Go To surface combining reviewed Places, recent per-pane history,
  direct bounded absolute paths and provider-validated directory completions.
- Serialize completion subprocesses to one in flight plus one latest pending
  query; stale replies are revision-rejected and closing the surface cancels
  publication.
- Add an application-local searchable command palette backed by ten fixed opaque
  host action IDs. QML receives localized label IDs, shortcuts and enabled state,
  but no action ID, argv, executable or desktop-global shortcut authority.
- Add `Ctrl+L` Go To and `Ctrl+Shift+P` palette entry points to both the legacy
  GUI and read-only workspace panes.
- Add hostile completion, hidden-ID, localization, keyboard, offscreen overlay,
  result-cap and path-normalization tests.

## 0.2.0-alpha.2

- Add the C11 `batch-rename` plan/apply action with prefix, suffix-before-extension
  and literal-replacement rules over 1–256 sources in one canonical directory.
- Emit deterministic before/after rows through
  `synapse.files.batch-rename.{plan,apply}/v1`; bind confirmation to source,
  destination, parent and exact filesystem revisions.
- Reject existing destinations, no-op rows, duplicate or hard-linked sources,
  invalid UTF-8/control names, cross-directory selections, collisions and rules
  beyond 128 UTF-8 bytes.
- Apply with directory-fd-relative Linux `renameat2(RENAME_NOREPLACE)`, verify
  identities before and after every move, fsync the directory and roll back prior
  rows in reverse order on a mid-transaction failure.
- Add a guarded Qt preview that exposes names only. QML supplies a bounded rule;
  the host resolves selected paths, validates the C contract and retains revision
  and backend confirmation tokens privately.
- Add deterministic CLI, rollback, stale-revision, hostile-contract, localization
  and offscreen before/after preview coverage.

## 0.2.0-alpha.1

- Add an opt-in, read-only tabs and split-panes workspace preview without changing
  the accepted CLI/TUI or Alpha 2 graphical mutation surface.
- Bound workspaces to four tabs, two panes per tab and 32 history entries per
  pane; keep location, local filter, hidden-file state and grid/list mode
  independent for every pane.
- Add tab reordering, pane swapping, shared Places and inspector presentation,
  and an atomically saved `synapse.files.layout/v1` workspace contract.
- Reject unknown layout majors, malformed paths, excessive histories and layouts
  over 256 KiB; store accepted layouts with owner-only file permissions.
- Enforce read-only workspace panes in the Qt host so presentation cannot invoke
  create, rename, copy, move, Trash or apply operations.
- Stop outstanding bounded backend processes safely when tabs or workspaces are
  closed, eliminating destruction-time process races.

## 0.1.0-alpha.2

- Add a polished Qt 6/Qt Quick graphical file browser while retaining the C11
  CLI/TUI as the filesystem authority.
- Add guarded graphical create, rename, copy, move and Trash plan/apply flows.
- Add grid/list navigation, Places, bounded search, text and image previews,
  semantic theme icons and safe opening.
- Route Markdown, AsciiDoc and reStructuredText to Synapse Doc and `.synchart`
  bundles to the native Synapse Chart TUI through fixed direct-argv Foot viewer
  families, without requiring a browser.
- Add locale-neutral `places`, bounded `list` and structured `open` contracts.
- Add complete Italian and English ID-based catalogs with live switching.
- Add exact schema validation, bounded direct-argv subprocesses, hostile-schema
  rejection, offscreen QML gates and GUI backend mutation tests.
- Make the TUI Places pane keyboard-accessible with explicit focus, Tab/Shift+Tab
  and Left transitions, safe focus-scoped shortcuts and a usable compact layout.
- Add a theme-safe semantic icon palette with vivid 256-color and portable ANSI
  modes for folders, code, documents, media, archives and other data classes.

## 0.1.0-alpha.1

- Publish the standalone CLI-first `synapse-files` source repository.
- Provide guarded file mutation and Freedesktop Trash contracts.
- Provide the three-pane ncurses manager, rich icon fallbacks and bounded opener.
- Add guarded ZIP/TAR archive list, creation, extraction and preview.
