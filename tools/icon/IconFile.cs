// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The Guide's icon as an .ico, drawn by the Guide's own code, for the build to
// embed in the exe: Explorer, the drive and Settings > Apps show the exe's
// icon, not the one the Guide draws for its tray icon at run time.
//
//   IconFile out.ico

using System.Drawing;
using System.Drawing.Imaging;
using System.IO;

namespace LizardKing
{
	static class IconFile
	{
		// the sizes Windows picks from, 100% to 300% scaling, and 256 for
		// Explorer's large views
		static readonly int[] Sizes = { 16, 20, 24, 32, 40, 48, 64, 256 };

		static void Main(string[] args)
		{
			var pngs = new byte[Sizes.Length][];
			for (int i = 0; i < Sizes.Length; i++)
				using (var bmp = Program.DrawIcon(Sizes[i]))
				using (var ms = new MemoryStream()) {
					bmp.Save(ms, ImageFormat.Png);
					pngs[i] = ms.ToArray();
				}
			// ICONDIR, then an ICONDIRENTRY per size; each image is a
			// PNG, which Windows reads in .ico files since Vista
			using (var w = new BinaryWriter(File.Create(args[0]))) {
				w.Write((short)0);
				w.Write((short)1);
				w.Write((short)Sizes.Length);
				int offset = 6 + 16 * Sizes.Length;
				for (int i = 0; i < Sizes.Length; i++) {
					// 0 means 256
					w.Write((byte)(Sizes[i] & 0xFF));
					w.Write((byte)(Sizes[i] & 0xFF));
					w.Write((byte)0);
					w.Write((byte)0);
					w.Write((short)1);
					w.Write((short)32);
					w.Write(pngs[i].Length);
					w.Write(offset);
					offset += pngs[i].Length;
				}
				foreach (var png in pngs)
					w.Write(png);
			}
		}
	}
}
