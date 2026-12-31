# RNNoise v0.1.1, copie pour REKA

Source : <https://github.com/xiph/rnnoise>, étiquette `v0.1.1`, licence BSD 3 clauses (`COPYING`).

Seuls `include/` et `src/` (sans les scripts d'entraînement) sont repris. Une seule modification : les cinq tableaux
de taille variable de `celt_lpc.c` et `pitch.c` passent par la macro `RNN_VLA` (`common.h`), que Visual C++ accepte.
