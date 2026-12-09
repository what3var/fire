"""Makes spark-icons.ttf - the symbols of spark's tool strips and buttons - from the Material Design Icons (Pictogrammers, Apache 2.0:
LICENSE-MaterialDesignIcons.txt), as the C# spark took them (src/fire.Editor: MainWindow.axaml, Assets/icons/Material-*.png).

The font has one glyph per name of ICONS, at U+E000 on in that order (SparkApp.Icons.Glyph knows them by the same order: keep both in step).
The glyphs fill the em square (24 x 24 units of an icon = 1 em; ascent 1 em, descent 0), so a glyph drawn at size s is the icon at s x s pixels.

usage (needs Python with fontTools and the npm package @mdi/js 7.x unpacked somewhere):
    npm pack @mdi/js@7.4.47 && tar xzf mdi-js-7.4.47.tgz
    python3 make-icons.py package/mdi.js spark-icons.ttf
"""
import re
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.svgLib.path import parse_path

# (spark's name, the Material Design Icons name) - the order is the code point: U+E000 + index
ICONS = [
    ("Menu", "mdiMenu"),
    ("Save", "mdiContentSave"),
    ("SaveAll", "mdiContentSaveAll"),
    ("Undo", "mdiUndo"),
    ("Redo", "mdiRedo"),
    ("Cut", "mdiContentCut"),
    ("Copy", "mdiContentCopy"),
    ("Paste", "mdiContentPaste"),
    ("Find", "mdiMagnify"),
    ("Play", "mdiPlay"),
    ("Restart", "mdiRestart"),
    ("Stop", "mdiStop"),
    ("StepOver", "mdiDebugStepOver"),
    ("StepInto", "mdiDebugStepInto"),
    ("StepOut", "mdiDebugStepOut"),
    ("Breakpoint", "mdiCircleMedium"),
    ("Build", "mdiCubeOutline"),
    ("Publish", "mdiPublish"),
    ("Settings", "mdiCog"),
    ("Wrap", "mdiWrap"),
    ("Comment", "mdiCommentOutline"),
    ("Rename", "mdiRenameOutline"),
    ("Delete", "mdiTrashCanOutline"),
    ("Error", "mdiCloseCircleOutline"),
    ("Warning", "mdiAlertOutline"),
    ("Info", "mdiInformationOutline"),
    ("Fold", "mdiUnfoldLessHorizontal"),
    ("Up", "mdiArrowUp"),
    ("Down", "mdiArrowDown"),
    ("Back", "mdiArrowLeft"),
    ("Forward", "mdiArrowRight"),
    ("Home", "mdiHomeOutline"),
    ("Folder", "mdiFolderOpen"),
    ("File", "mdiFileOutline"),
    ("NewFile", "mdiFilePlusOutline"),
    ("NewFolder", "mdiFolderPlusOutline"),
    ("Close", "mdiClose"),
    ("Check", "mdiCheck"),
    ("Add", "mdiPlus"),
    ("Refresh", "mdiRefresh"),
    ("Script", "mdiScriptOutline"),
    ("Pause", "mdiPause"),
    ("Download", "mdiDownload"),
    ("Extension", "mdiPuzzleOutline"),
    ("Robot", "mdiRobotOutline"),
    ("Tools", "mdiTools"),
    # the assistant of the first start and the welcome dialog
    ("Translate", "mdiTranslate"),
    ("ThemeSystem", "mdiThemeLightDark"),
    ("ThemeDark", "mdiWeatherNight"),
    ("ThemeLight", "mdiWhiteBalanceSunny"),
    ("Git", "mdiGit"),
    ("Circuit", "mdiChip"),
    ("NewProject", "mdiPackageVariantPlus"),
    ("NewScript", "mdiScriptTextOutline"),
    ("Open", "mdiFolderOpenOutline"),
    ("Recent", "mdiHistory"),
    ("Summary", "mdiClipboardCheckOutline"),
    ("Flame", "mdiFire"),
    ("Candle", "mdiCandle"),
    ("Stone", "mdiCircleHalfFull"),
    # the output of a program: its own console window or the Output panel (the toggle of the Run strip)
    ("Console", "mdiConsole"),
    # the tools of the editors (the extensions name them in Spark.ToolItem.Icon): the icons of the C# spark for the same commands
    # (MainWindow.axaml: the simulation strip, Assets/icons/Circuit-*.png; Theme/ToolIcons.cs), else the fitting Material Design Icon
    ("PlaySpeed", "mdiPlaySpeed"),
    ("RotateLeft", "mdiRotateLeft"),
    ("RotateRight", "mdiRotateRight"),
    ("FlipHorizontal", "mdiFlipHorizontal"),
    ("FlipVertical", "mdiFlipVertical"),
    ("Fit", "mdiFitToScreenOutline"),
    ("CircuitProperties", "mdiOfficeBuildingCog"),
    ("Samples", "mdiSchoolOutline"),
    ("Import", "mdiInvoiceImportOutline"),
    ("LayerDown", "mdiArrowDownBold"),
    ("LayerUp", "mdiArrowUpBold"),
    ("Palette", "mdiPaletteOutline"),
    ("Size", "mdiResize"),
    ("Animation", "mdiAnimationPlayOutline"),
    ("Preview", "mdiEyeOutline"),
    ("Export", "mdiExport"),
    ("Extrude", "mdiArrowExpandUp"),
    ("Move", "mdiCursorMove"),
    ("Scale", "mdiArrowExpand"),
    ("Rotate3d", "mdiRotate3dVariant"),
    ("FlipFaces", "mdiSwapVertical"),
    ("Hide", "mdiEyeOffOutline"),
    ("DiagramRemove", "mdiVectorSquareRemove"),
    ("Entity", "mdiTablePlus"),
    ("Enum", "mdiFormatListBulleted"),
    ("Type", "mdiCodeBraces"),
    ("FieldAdd", "mdiPlaylistPlus"),
    ("DatabaseImport", "mdiDatabaseImportOutline"),
    ("DatabaseCreate", "mdiDatabasePlusOutline"),
    ("Migration", "mdiDatabaseArrowRightOutline"),
    ("GoTo", "mdiPageNextOutline"),
    ("ActualSize", "mdiNumeric1BoxOutline"),
    ("Help", "mdiHelpCircleOutline"),
    ("Code", "mdiCodeTags"),
    ("Grid", "mdiGrid"),
    # the selectors of the small mode's pill
    ("Tune", "mdiTuneVariant"),
]

UPM = 1200          # units per em; an icon's 24 units are one em
SCALE = UPM / 24.0


def main():
    js, out = sys.argv[1], sys.argv[2]
    paths = dict(re.findall(r'export var (\w+) = "([^"]+)";', open(js, encoding="utf-8").read()))
    names = [".notdef"] + ["icon" + n for n, _ in ICONS]
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(names)
    fb.setupCharacterMap({0xE000 + i: "icon" + n for i, (n, _) in enumerate(ICONS)})
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for spark, mdi in ICONS:
        pen = TTGlyphPen(None)
        # SVG: y down from the top of the 24 x 24 box; the font: y up from the base line, which is the bottom of the box
        parse_path(paths[mdi], Cu2QuPen(TransformPen(pen, (SCALE, 0, 0, -SCALE, 0, UPM)), max_err=1.0, reverse_direction=True))
        glyphs["icon" + spark] = pen.glyph()
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({n: (UPM, 0) for n in names})
    fb.setupHorizontalHeader(ascent=UPM, descent=0)
    fb.setupNameTable({"familyName": "spark icons", "styleName": "Regular",
                       "copyright": "Material Design Icons by Pictogrammers (Apache License 2.0)"})
    fb.setupOS2(sTypoAscender=UPM, sTypoDescender=0, usWinAscent=UPM, usWinDescent=0)
    fb.setupPost()
    fb.save(out)
    print("%s: %d icons" % (out, len(ICONS)))


if __name__ == "__main__":
    main()
