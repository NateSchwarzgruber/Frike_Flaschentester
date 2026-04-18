import re
import numpy as np
from PIL import Image

# Pfad zur .h Datei
header_file = "background_image.h"

# Header-Datei einlesen
with open(header_file, "r") as f:
    text = f.read()

# Breite und Höhe auslesen
width = int(re.search(r'background_image_width\s*=\s*(\d+)', text).group(1))
height = int(re.search(r'background_image_height\s*=\s*(\d+)', text).group(1))

# Array-Inhalt extrahieren
matches = re.findall(r'0x[0-9A-Fa-f]+', text)
pixels = [int(m, 16) for m in matches]

# In NumPy-Array umwandeln
arr = np.array(pixels, dtype=np.uint16).reshape((height, width))

# Funktion zum Umrechnen RGB565 → RGB888
def rgb565_to_rgb888(val):
    r = ((val >> 11) & 0x1F) << 3
    g = ((val >> 5) & 0x3F) << 2
    b = (val & 0x1F) << 3
    return (r, g, b)

# Neues Bild erstellen
img = Image.new("RGB", (width, height))
for y in range(height):
    for x in range(width):
        img.putpixel((x, y), rgb565_to_rgb888(arr[y, x]))

# Speichern
output_file = "background.png"
img.save(output_file)
print(f"✅ Bild gespeichert als {output_file}")
