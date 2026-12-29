# The pictures of the port's achievements: our own drawing, lamp light on dark wood. python3 make.py (needs cairocffi)
import math, cairocffi as cairo
N = 160
def begin():
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, N, N); c = cairo.Context(s); g = cairo.RadialGradient(80, 74, 6, 80, 80, 112); g.add_color_stop_rgb(0, .36, .13, .07); g.add_color_stop_rgb(.55, .15, .06, .045); g.add_color_stop_rgb(1, .045, .03, .03)
    c.set_source(g); c.paint(); c.set_line_cap(cairo.LINE_CAP_ROUND); c.set_line_join(cairo.LINE_JOIN_ROUND); return s, c
def gold(c, a=1): g = cairo.LinearGradient(0, 26, 0, 136); g.add_color_stop_rgba(0, 1, .90, .66, a); g.add_color_stop_rgba(1, .76, .47, .22, a); c.set_source(g)
def dark(c): c.set_source_rgb(.10, .045, .035)
def glow(c, x, y, r, k=.55): g = cairo.RadialGradient(x, y, 0, x, y, r); g.add_color_stop_rgba(0, 1, .55, .22, k); g.add_color_stop_rgba(1, 1, .4, .1, 0); c.set_source(g); c.arc(x, y, r, 0, 7); c.fill()
def camera(c):
    glow(c, 80, 84, 60); gold(c); c.rectangle(30, 56, 100, 62); c.fill(); c.rectangle(58, 42, 44, 16); c.fill(); dark(c); c.arc(80, 87, 25, 0, 7); c.fill(); gold(c); c.set_line_width(4); c.arc(80, 87, 18, 0, 7); c.stroke(); c.arc(80, 87, 7, 0, 7); c.fill(); dark(c); c.rectangle(38, 64, 12, 7); c.fill(); c.rectangle(110, 64, 12, 7); c.fill()
def lantern(c):
    glow(c, 80, 86, 66, .8); gold(c); c.move_to(38, 52); c.curve_to(60, 46, 70, 38, 80, 30); c.curve_to(90, 38, 100, 46, 122, 52); c.close_path(); c.fill(); c.set_source_rgb(.92, .26, .12); c.rectangle(54, 58, 52, 50); c.fill(); gold(c); c.set_line_width(5); c.rectangle(54, 58, 52, 50); c.stroke(); c.move_to(80, 58); c.line_to(80, 108); c.move_to(54, 83); c.line_to(106, 83); c.set_line_width(3); c.stroke(); c.rectangle(46, 111, 68, 8); c.fill(); c.rectangle(66, 119, 28, 14); c.fill()
def ghost(c):
    glow(c, 80, 74, 58, .35); g = cairo.LinearGradient(0, 30, 0, 138); g.add_color_stop_rgba(0, .93, .93, 1, .95); g.add_color_stop_rgba(.6, .72, .78, .92, .7); g.add_color_stop_rgba(1, .6, .7, .9, 0); c.set_source(g)
    c.move_to(80, 30); c.curve_to(106, 30, 108, 58, 104, 78); c.curve_to(112, 98, 116, 120, 108, 138); c.curve_to(98, 124, 92, 136, 84, 140); c.curve_to(74, 128, 64, 140, 54, 138); c.curve_to(46, 120, 48, 98, 56, 78); c.curve_to(52, 58, 54, 30, 80, 30); c.fill()
    dark(c); c.save(); c.translate(70, 62); c.scale(1, 1.5); c.arc(0, 0, 4.6, 0, 7); c.restore(); c.fill(); c.save(); c.translate(90, 62); c.scale(1, 1.5); c.arc(0, 0, 4.6, 0, 7); c.restore(); c.fill()
def moon(c):
    glow(c, 80, 78, 64, .45); c.push_group(); gold(c); c.arc(80, 78, 42, 0, 7); c.fill(); c.set_operator(cairo.OPERATOR_DEST_OUT); c.arc(98, 68, 38, 0, 7); c.fill(); c.pop_group_to_source(); c.paint(); c.set_source_rgb(.72, .10, .07)
    for x, y, r in ((104, 104, 7), (117, 119, 4), (96, 122, 3)): c.arc(x, y, r, 0, 7); c.fill()
def book(c):
    glow(c, 80, 84, 60, .4); gold(c)
    for m in (1, -1): c.save(); c.translate(80, 0); c.scale(m, 1); c.move_to(2, 54); c.curve_to(16, 42, 36, 42, 50, 48); c.line_to(50, 112); c.curve_to(36, 106, 16, 106, 2, 118); c.close_path(); c.fill(); c.restore()
    dark(c); c.set_line_width(3)
    for m in (1, -1):
        for y in (64, 76, 88): c.move_to(80 + m * 12, y + 1); c.curve_to(80 + m * 22, y - 5, 80 + m * 30, y - 5, 80 + m * 40, y - 3); c.stroke()
def torii(c):
    glow(c, 80, 92, 60, .5); gold(c); c.move_to(24, 42); c.curve_to(60, 52, 100, 52, 136, 42); c.line_to(132, 58); c.curve_to(100, 64, 60, 64, 28, 58); c.close_path(); c.fill(); c.rectangle(38, 72, 84, 8); c.fill(); c.rectangle(75, 60, 10, 14); c.fill()
    for m in (1, -1): c.move_to(80 + m * 28, 60); c.line_to(80 + m * 38, 60); c.line_to(80 + m * 43, 132); c.line_to(80 + m * 32, 132); c.close_path(); c.fill()
def key(c):
    glow(c, 80, 80, 58, .4); c.save(); c.translate(80, 80); c.rotate(-.7); gold(c); c.set_line_width(9); c.arc(-30, 0, 17, 0, 7); c.stroke(); c.move_to(-12, 0); c.line_to(50, 0); c.stroke(); c.rectangle(28, 0, 8, 20); c.fill(); c.rectangle(43, 0, 8, 15); c.fill(); c.restore()
def butterfly(c):
    glow(c, 80, 78, 66, .6); g = cairo.RadialGradient(80, 80, 8, 80, 80, 66); g.add_color_stop_rgb(0, 1, .62, .30); g.add_color_stop_rgb(.55, .86, .16, .09); g.add_color_stop_rgb(1, .42, .03, .03)
    for m in (1, -1):
        c.save(); c.translate(80, 0); c.scale(m, 1); c.set_source(g if m == 1 else g); c.move_to(3, 74); c.curve_to(14, 44, 44, 28, 60, 38); c.curve_to(64, 58, 48, 82, 4, 84); c.close_path(); c.move_to(4, 86); c.curve_to(34, 84, 48, 96, 42, 112); c.curve_to(32, 128, 12, 116, 3, 92); c.close_path()
        c.set_source_rgb(.88, .17, .10); c.fill_preserve(); gold(c); c.set_line_width(2.6); c.stroke(); c.move_to(6, 78); c.line_to(48, 46); c.move_to(6, 80); c.line_to(50, 62); c.move_to(6, 90); c.line_to(34, 108); c.set_line_width(1.8); c.stroke(); c.move_to(1, 64); c.curve_to(6, 50, 12, 44, 18, 42); c.set_line_width(2.2); c.stroke(); c.restore()
    gold(c); c.save(); c.translate(80, 86); c.scale(1, 5.4); c.arc(0, 0, 4.2, 0, 7); c.restore(); c.fill()
for f in (camera, lantern, ghost, moon, book, torii, key, butterfly): s, c = begin(); f(c); s.write_to_png(f.__name__ + '.png')
