#!/usr/bin/env python3
"""Converts the images in a Windows icon file into a macOS icon file. Usage: ico2icns.py <input.ico> <output.icns>"""
import os
import struct
import subprocess
import sys
import tempfile

source_path, output_path = sys.argv[1:3]
with open(source_path, 'rb') as source:
	data = source.read()
count = struct.unpack_from('<H', data, 4)[0]
images = {}
for index in range(count):
	width, _, _, _, _, bits, size, offset = struct.unpack_from('<BBBBHHII', data, 6 + index * 16)
	width = width or 256
	if width not in images or bits > images[width][0]:
		images[width] = (bits, size, offset)

# Build the icon from the largest image, which is resized with the "sips" system tool.
with tempfile.TemporaryDirectory() as temp:
	bits, size, offset = images[max(images)]
	single = os.path.join(temp, 'source.ico')
	with open(single, 'wb') as output:
		edge = max(images) & 0xFF
		output.write(struct.pack('<HHH', 0, 1, 1) + struct.pack('<BBBBHHII', edge, edge, 0, 0, 1, bits, size, 22) + data[offset:offset + size])
	iconset = os.path.join(temp, 'icon.iconset')
	os.mkdir(iconset)
	for points in (16, 32, 128, 256):
		for scale in (1, 2):
			name = 'icon_%dx%d%s.png' % (points, points, '@2x' if scale == 2 else '')
			subprocess.run(['sips', '-s', 'format', 'png', '-z', str(points * scale), str(points * scale), single, '--out', os.path.join(iconset, name)], check=True, stdout=subprocess.DEVNULL)
	subprocess.run(['iconutil', '-c', 'icns', iconset, '-o', output_path], check=True)
