#!/usr/bin/env python3
"""Встраивает сеть в исходники: mittens.nnue -> src/net_data.c

Пример:
	python3 tools/export_net.py mittens.nnue src/net_data.c
"""
import sys


def main():
	src, dst = sys.argv[1], sys.argv[2]
	data = open(src, "rb").read()
	with open(dst, "w") as f:
		f.write("/* Сгенерировано tools/export_net.py из %s, не править руками. */\n" % src.split("/")[-1])
		f.write("const unsigned int mittens_net_size = %d;\n" % len(data))
		f.write("const unsigned char mittens_net_data[%d] = {\n" % len(data))
		for i in range(0, len(data), 24):
			chunk = data[i:i + 24]
			f.write("\t" + ",".join(str(b) for b in chunk) + ",\n")
		f.write("};\n")
	print("written %s (%d bytes of network)" % (dst, len(data)))


if __name__ == "__main__":
	main()
