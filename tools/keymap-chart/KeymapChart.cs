// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The README's pictures, drawn by the Guide's own code so they look as it
// does: the icon (the Guide's, and the exe's), and two charts. The button map is the Guide's two panels without its key map, so
// both controllers are the same size. The key map is the small key map overlay:
// each pad's pages in its own box, each page where the other thumb rests to
// pick it, mirrored onto this pad (home in the top inner corner of both).
//
//   KeymapChart buttonmap.png keymap.png icon.png < "~K pad zone k0..k7" lines
//   (tools/keymap-lines.ps1)

using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace LizardKing
{
	static class KeymapChart
	{
		[DllImport("shcore.dll")]
		static extern int SetProcessDpiAwareness(int value);

		// pixels per Guide pixel, for a sharp picture on a high-DPI screen
		const int S = 2;
		// the small key map's grid in its overlay: margin and span
		const int GridAt = 12, Grid = 140, PadGap = 64;
		const int Tile = Grid + 8, TileGap = 10, PadIn = 16, Margin = 24;

		class Shot : KeyOverlay
		{
			public Shot(int[,,] km)
			{
				Small = true;
				Status = Connected();
				OnKeymap(km);
			}

			// pad's grid with the other thumb resting on zone and its
			// own thumb on NoZone, which lights no cell
			public Bitmap PadGrid(int pad, int zone)
			{
				OnState(pad == PadR ?
					new PuckState(LayerKbd, NoZone, zone, false) :
					new PuckState(LayerKbd, zone, NoZone, false));
				var all = new Bitmap(ClientSize.Width * S,
						     ClientSize.Height * S,
						     PixelFormat.Format32bppPArgb);
				using (var g = Graphics.FromImage(all)) {
					g.ScaleTransform(S, S);
					g.Clear(Theme.Bg);
					Draw(g, ClientRectangle);
				}
				int x = pad == PadL ? GridAt : GridAt + Grid + PadGap;
				var src = new Rectangle((x - 4) * S, (GridAt - 4) * S,
							Tile * S, Tile * S);
				using (all)
					return all.Clone(src, all.PixelFormat);
			}
		}

		class GuideShot : GuideWindow
		{
			public GuideShot() : base(null)
			{
				OnStatus(Connected());
			}

			// the whole window with layer's panel lit
			public Bitmap Picture(int layer, float scale)
			{
				OnState(new PuckState(layer, NoZone, NoZone, false));
				var bmp = new Bitmap((int)(ClientSize.Width * scale),
						     (int)(ClientSize.Height * scale),
						     PixelFormat.Format32bppPArgb);
				using (var g = Graphics.FromImage(bmp)) {
					g.ScaleTransform(scale, scale);
					Draw(g, ClientRectangle);
				}
				return bmp;
			}
		}

		static CtlStatus Connected()
		{
			return new CtlStatus { Connected = true, Battery = 80,
					       Rssi = 60, Serial = "-" };
		}

		// Both panels lit: the left half from a picture with the
		// controller layer in use, the right half from one with the
		// keyboard's. The title bar's chords act on the Guide on screen,
		// so the picture leaves it out and closes the outline above the
		// panels. Laid out w Guide pixels wide at the key map's scale.
		static void ButtonMap(string path, int w)
		{
			const int Gap = 16, Top = TitleBar.Height;
			var shot = new GuideShot();
			int art = (int)(((w - 3 * Gap) / 2 - 20) *
					ControllerArt.World.Height /
					ControllerArt.World.Width);
			int h = Gap + art + 44 + Gap;
			shot.ClientSize = new Size(w, Top + art + 44 + Gap);
			using (var ctl = shot.Picture(0, S))
			using (var kbd = shot.Picture(KeyOverlay.LayerKbd, S))
			using (var map = new Bitmap(w * S, h * S)) {
				using (var g = Graphics.FromImage(map)) {
					g.Clear(Theme.Bg);
					int half = w * S / 2, body = (h - Gap) * S;
					g.DrawImage(ctl, new Rectangle(0, Gap * S, half, body),
						    new Rectangle(0, Top * S, half, body),
						    GraphicsUnit.Pixel);
					g.DrawImage(kbd,
						    new Rectangle(half, Gap * S, half, body),
						    new Rectangle(half, Top * S, half, body),
						    GraphicsUnit.Pixel);
					g.SmoothingMode = SmoothingMode.AntiAlias;
					g.ScaleTransform(S, S);
					using (var pen = new Pen(Theme.Edge, 2))
					using (var p = Shape.Round(
						       new RectangleF(1, 1, w - 2, h - 2),
						       Shape.Window - 1))
						g.DrawPath(pen, p);
				}
				map.Save(path, ImageFormat.Png);
			}
		}

		// The overlay paints both pads, each from the other's zone: a
		// thumb on no pad zone still names a page, so the key map gets an
		// empty one past the nine real zones for it.
		const int NoZone = 9;

		static int[,,] ReadKeymap()
		{
			var km = new int[2, NoZone + 1, 8];
			string line;
			while ((line = Console.ReadLine()) != null) {
				var f = line.Trim().Split(' ');
				if (f.Length != 11 || f[0] != "~K")
					continue;
				int pad = Convert.ToInt32(f[1], 16);
				int zone = Convert.ToInt32(f[2], 16);
				for (int k = 0; k < 8; k++)
					km[pad, zone, k] = Convert.ToInt32(f[3 + k], 16);
			}
			return km;
		}

		[STAThread]
		static void Main(string[] args)
		{
			SetProcessDpiAwareness(2);
			var shot = new Shot(ReadKeymap());
			int padW = 3 * Tile + 2 * TileGap + 2 * PadIn;
			int w = 2 * Margin + 2 * padW + 48, h = 2 * Margin + padW;

			using (var chart = new Bitmap(w * S, h * S)) {
				using (var g = Graphics.FromImage(chart)) {
					g.SmoothingMode = SmoothingMode.AntiAlias;
					g.ScaleTransform(S, S);
					g.Clear(Theme.Bg);
					for (int side = 0; side < 2; side++) {
						int pad = side == 0 ? KeyOverlay.PadL :
							  KeyOverlay.PadR;
						int x0 = Margin + side * (padW + 48);
						using (var p = Shape.Round(
							       new RectangleF(x0, Margin, padW, padW),
							       56))
						using (var pen = new Pen(Theme.Edge, 2))
							g.DrawPath(pen, p);
						for (int z = 0; z < 9; z++) {
							int col = 2 - z % 3, row = z / 3;
							int x = x0 + PadIn + col * (Tile + TileGap);
							int y = Margin + PadIn + row * (Tile + TileGap);
							using (var tile = shot.PadGrid(pad, z))
								g.DrawImage(tile, x, y, Tile, Tile);
						}
					}
				}
				chart.Save(args[1], ImageFormat.Png);
			}
			ButtonMap(args[0], w);
			using (var icon = Program.DrawIcon(256))
				icon.Save(args[2], ImageFormat.Png);
		}
	}
}
