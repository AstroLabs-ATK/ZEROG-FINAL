# Vita test app B5 (version 04.00, title ID ZEROGB005, same packaging as the first test)
One run, about 12 minutes, blank screen. Sections (a failed section is skipped and logged):
1 clock probe; 2-3 every module and both racks at 444 and 333 MHz (noise, silence with flush-to-zero off/on, worst block);
4 racks at 222 MHz; 5 the same modules built -O3 -ffast-math -mfpu=neon; 6 float Tube 1x/2x/4x vs the double Tube;
7 racks with the bus at 166 MHz; 8 texture rack and character rack on two cores at once; 9 LIVE AUDIO, a quiet tone through
both racks on a high-priority pinned thread (about 25 s; keep the volume low); 10 a request for 500 MHz (expected to be refused
without an overclock plugin; harmless).
`ux0:data/zerog/B5_progress.txt` names the running section. Results: `ux0:data/zerog/B5_bench.csv`, finished when `B5_DONE.txt` exists.
User-mode app, no kernel plugin. Clocks are put back to 333 MHz at the end.
