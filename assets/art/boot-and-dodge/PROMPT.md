# Cyber boot / Bobo dodge art

Tool: built-in imagegen. Generated 2026-11-07, no fallback API.
Output: boot-hero-source.png. All displayed text and chrome are native LVGL.

Prompt: one square pixel-art illustration actually packed into a handheld boot
screen at 168×168; preserve reference Bobo's short dark hair, human face, brown
bear-ear hood with tiny bear muzzle, brown overalls, cyan wrist band and pink
suspender buttons. Bobo runs right/front through an angular cyan portal, with
magenta motion streaks, tiny lime signals and a compact dark navy skyline.
Strong readable silhouette, happy determined expression, feet fully in frame.
Firm pixel clusters and limited palette; flat #070b17 outer background. No text,
logo, UI, number, watermark, dog, egg, bloom or scattered tiny visual noise.

References: bobo-cyber-actions-v1.png from the user's named pocket-pet chat
(01a1afd4-bf0f-7903-93c4-541735db7b9a), plus this firmware's cyber-ui-design.png.
Original source sheet copied read-only as bobo-actions-source.png. The native
48px running and 64px idle sprites retain that project's original character.

FoloToy wordmark is copied from Xiaozhi .14 pinned commit
d531746c7cf0d5053f774e014f67568e6fde884a. The brand and character remain their
owner's marks. See REFERENCE-NOTICE.txt and manifest.json for provenance/hashes.
Deterministic packing: python tools/build_play_art.py. No full-screen bitmap,
runtime scaling, frame buffer or animation decoding is required.

## Launcher revision requested by user

Built-in imagegen output launcher-source.png is a 3×2 production atlas,
ordered answer, vocabulary, tomato, room, Bobo game, video. Prompt: six bold
cyberpunk pixel-art icons for native64px squares, each centered at80%cell size,
uniform #070b17 background; no labels, borders or UI. Purple oracle cube with
cyan question mark; open electronic book with lime pages and A; magenta tomato
alarm clock; paired cyan/magenta radios with lime arcs; reference bear-hood Bobo
running with cyan trail; cyan video portal with magenta play triangle. Cohesive
16-bit chunky forms, dark outline, no blur/bloom/microdetail. References were
the copied Bobo action sheet and current cyber UI design. Actual raw output
and hashes are included; packing performs deterministic 3×2 cell crops and optical-size alignment.

## v0.4 名片入口
Built-in imagegen: one chunky three-quarter electronic ID badge, clipped onto a second photograph; portrait silhouette in lime, cyan luminous bezel, magenta corner tab and two short golden marks. Bold 16-bit pixel steps legible at 55×43, transparent background, no text. Source: nav-card-source.png. The generator normalizes the alpha bounds, fits the badge to the existing launcher grid, then packs native RGB565. Other five launcher icons retain the existing design.
