"""Le moteur demande des bibliothèques qu'un serveur d'essai n'a pas : ffmpeg.dll (clips vidéo) et qwave.dll (priorité réseau).
Aucune ne touche au son. On les remplace par des coquilles dont les fonctions ne font rien.   coquilles.py <dossier du module>"""
import os
import subprocess
import sys

import pefile

dossier = sys.argv[1]
pe = pefile.PE(os.path.join(dossier, "discord_voice.node"), fast_load=True)
pe.parse_data_directories([pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
systeme = os.path.join(os.environ.get("SystemRoot", ""), "System32")
for entree in pe.DIRECTORY_ENTRY_IMPORT:
    nom = entree.dll.decode()
    if nom.lower().startswith(("api-ms-", "ext-ms-")) or any(os.path.exists(os.path.join(d, nom)) for d in (dossier, systeme)):
        continue
    source = os.path.join(dossier, nom + ".c")
    with open(source, "w") as f:
        f.writelines(f"__declspec(dllexport) long long {i.name.decode()}(void) {{ return 0; }}\n" for i in entree.imports)
    print(f"{nom} : coquille de {len(entree.imports)} fonctions", flush=True)
    if "--sans-compiler" not in sys.argv:
        subprocess.run(["gcc", "-shared", "-fno-builtin", "-w", "-o", os.path.join(dossier, nom), source], check=True)
    os.remove(source)
