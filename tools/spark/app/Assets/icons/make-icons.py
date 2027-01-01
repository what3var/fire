"""Makes spark-icons.ttf - the symbols of spark's tool strips and buttons - from the Material Design Icons (Pictogrammers, Apache 2.0:
LICENSE-MaterialDesignIcons.txt).

The font has one glyph per name of ICONS, at U+E000 on in that order (SparkApp.Icons.Glyph knows them by the same order: keep both in step).
The glyphs fill the em square (24 x 24 units of an icon = 1 em; ascent 1 em, descent 0), so a glyph drawn at size s is the icon at s x s pixels.

The same Material set gives the font of the standard library `ui` (packages/ui/Assets/ui-icons.ttf, family "ui icons": UI_ICONS below, UI.Icons.Order
in packages/ui/65_shapes.fire) - the symbols of the dialogs of `dialogs` (places, kinds of files, the navigation bar) and of any program with `ui`, which
must not depend on spark. Same rules: one glyph per name at U+E000 on, new names only at the end.

usage (needs Python with fontTools and the npm package @mdi/js 7.x unpacked somewhere):
    npm pack @mdi/js@7.4.47 && tar xzf mdi-js-7.4.47.tgz
    python3 make-icons.py package/mdi.js spark-icons.ttf
    python3 make-icons.py package/mdi.js ../../../../../packages/ui/Assets/ui-icons.ttf ui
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
    # Build: the hammer (compile); Publish: the package (the cube Build had until the toolbar was simplified, 12/2026)
    ("Build", "mdiHammer"),
    ("Publish", "mdiCubeOutline"),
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
    # the tools of the editors (the extensions name them in Spark.ToolItem.Icon): a symbol of the font per
    # command, the fitting Material Design Icon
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
    # the menus (the rows that have no symbol of a tool strip)
    ("SaveAs", "mdiContentSaveEditOutline"),
    ("Replace", "mdiFindReplace"),
    ("Debug", "mdiBugOutline"),
    ("Exit", "mdiExitToApp"),
    ("SelectAll", "mdiSelectAll"),
    ("Test", "mdiFlaskOutline"),
    ("Clean", "mdiBroom"),
    ("Cancel", "mdiCancel"),
    ("Package", "mdiPackageVariant"),
    # the Solution Explorer: solution, projects, folders, the kinds of files, references, the startup project, the folders that are not part of the project
    ("Solution", "mdiLayersTripleOutline"),
    ("ProjectProgram", "mdiApplicationOutline"),
    ("ProjectLibrary", "mdiBookOpenPageVariantOutline"),
    ("FolderClosed", "mdiFolderOutline"),
    ("FileXml", "mdiXml"),
    ("Biscuit", "mdiCookieOutline"),
    ("Markdown", "mdiLanguageMarkdownOutline"),
    ("FileJson", "mdiCodeJson"),
    ("FileConfig", "mdiFileCogOutline"),
    ("FileImage", "mdiFileImageOutline"),
    ("FileData", "mdiFileTableOutline"),
    ("FileText", "mdiFileDocumentOutline"),
    ("Startup", "mdiRocketLaunchOutline"),
    ("References", "mdiLinkVariant"),
    ("View", "mdiViewDashboardOutline"),
    ("FolderHidden", "mdiFolderEyeOutline"),
    ("FolderOff", "mdiFolderOffOutline"),
    # the hare of the Run tool strip (quick build)
    ("Rabbit", "mdiRabbit"),
    # the format tools of the Markdown editor (ext/markdown/format.fire; "Code" above is the inline code)
    ("Bold", "mdiFormatBold"),
    ("Italic", "mdiFormatItalic"),
    ("Strikethrough", "mdiFormatStrikethroughVariant"),
    ("Heading", "mdiFormatHeaderPound"),
    ("Bullets", "mdiFormatListBulleted"),
    ("Numbers", "mdiFormatListNumbered"),
    ("Tasks", "mdiFormatListChecks"),
    ("Quote", "mdiFormatQuoteClose"),
    ("Indent", "mdiFormatIndentIncrease"),
    ("Outdent", "mdiFormatIndentDecrease"),
    ("CodeBlock", "mdiCodeBlockTags"),
    ("Link", "mdiLinkVariant"),
    ("Rule", "mdiMinus"),
    # the notes of a project (docs/tools/notes.md) in the Solution Explorer: the notes folder, the todo list, the overview canvas (.xmd)
    ("Notes", "mdiNotebookOutline"),
    ("Todo", "mdiCheckboxMarkedOutline"),
    ("Overview", "mdiShapeOutline"),
    # the statistics of a native build (forge build --stats, the Run tool strip)
    ("Statistics", "mdiChartBar"),
    # the tool bar of the Solution Explorer: Collapse All, Expand All, Track Active Document (a switch), Properties
    ("CollapseAll", "mdiCollapseAllOutline"),
    ("ExpandAll", "mdiExpandAllOutline"),
    ("Track", "mdiCrosshairsGps"),
    ("Properties", "mdiFileCogOutline"),
    # the layout of the markup designer: the design view (filled) above the text, right of it
    ("SplitStacked", "mdiDockTop"),
    ("SplitSide", "mdiDockRight"),
    # the context menu of the design view: fill the parent, an event, the selection, the drawing order, align, make the same size, distribute
    ("Fill", "mdiArrowExpandAll"),
    ("Event", "mdiLightningBolt"),
    ("SelectChildren", "mdiSelectGroup"),
    ("SelectParent", "mdiFamilyTree"),
    ("BringToFront", "mdiArrangeBringToFront"),
    ("SendToBack", "mdiArrangeSendToBack"),
    ("BringForward", "mdiArrangeBringForward"),
    ("SendBackward", "mdiArrangeSendBackward"),
    ("AlignLeft", "mdiAlignHorizontalLeft"),
    ("AlignCenter", "mdiAlignHorizontalCenter"),
    ("AlignRight", "mdiAlignHorizontalRight"),
    ("AlignTop", "mdiAlignVerticalTop"),
    ("AlignMiddle", "mdiAlignVerticalCenter"),
    ("AlignBottom", "mdiAlignVerticalBottom"),
    ("SameWidth", "mdiArrowExpandHorizontal"),
    ("SameHeight", "mdiArrowExpandVertical"),
    ("SpreadAcross", "mdiAlignHorizontalDistribute"),
    ("SpreadDown", "mdiAlignVerticalDistribute"),
]

# the font of `ui` ("ui icons"): the navigation of the file dialogs, the places, the kinds of files, the symbols of the message boxes
UI_ICONS = [
    ("Back", "mdiArrowLeft"),
    ("Forward", "mdiArrowRight"),
    ("Up", "mdiArrowUp"),
    ("Refresh", "mdiRefresh"),
    ("Search", "mdiMagnify"),
    ("ChevronRight", "mdiChevronRight"),
    ("ChevronDown", "mdiChevronDown"),
    ("Home", "mdiHomeOutline"),
    ("Desktop", "mdiMonitor"),
    ("Documents", "mdiFileDocumentOutline"),
    ("Downloads", "mdiDownload"),
    ("Pictures", "mdiImageOutline"),
    ("Music", "mdiMusicNote"),
    ("Videos", "mdiMovieOpenOutline"),
    ("Drive", "mdiHarddisk"),
    ("Removable", "mdiUsbFlashDriveOutline"),
    ("Network", "mdiFolderNetworkOutline"),
    ("Recent", "mdiClockOutline"),
    ("Temporary", "mdiTimerSandEmpty"),
    ("Current", "mdiFolderMarkerOutline"),
    ("Folder", "mdiFolder"),
    ("FolderOpen", "mdiFolderOpen"),
    ("FolderOutline", "mdiFolderOutline"),
    ("NewFolder", "mdiFolderPlusOutline"),
    ("File", "mdiFileOutline"),
    ("FileText", "mdiFileDocumentOutline"),
    ("FileImage", "mdiFileImageOutline"),
    ("FileMusic", "mdiFileMusicOutline"),
    ("FileVideo", "mdiFileVideoOutline"),
    ("FileCode", "mdiFileCodeOutline"),
    ("FileArchive", "mdiFolderZipOutline"),
    ("FilePdf", "mdiFilePdfBox"),
    ("FileTable", "mdiFileTableOutline"),
    ("FileCog", "mdiFileCogOutline"),
    ("FileMarkdown", "mdiLanguageMarkdownOutline"),
    ("Fire", "mdiFire"),
    ("Close", "mdiClose"),
    ("Check", "mdiCheck"),
    ("Info", "mdiInformationOutline"),
    ("Warning", "mdiAlertOutline"),
    ("Error", "mdiCloseCircleOutline"),
    ("Question", "mdiHelpCircleOutline"),
    # (the symbols of message boxes, filled as in Windows 11: the disc or the triangle in colour, the sign cut out)
    ("MessageInformation", "mdiInformation"),
    ("MessageWarning", "mdiAlert"),
    ("MessageError", "mdiCloseCircle"),
    ("MessageQuestion", "mdiHelpCircle"),
]

UPM = 1200          # units per em; an icon's 24 units are one em
SCALE = UPM / 24.0


def main():
    js, out = sys.argv[1], sys.argv[2]
    ui = len(sys.argv) > 3 and sys.argv[3] == "ui"
    icons = UI_ICONS if ui else ICONS
    family = "ui icons" if ui else "spark icons"
    paths = dict(re.findall(r'export var (\w+) = "([^"]+)";', open(js, encoding="utf-8").read()))
    names = [".notdef"] + ["icon" + n for n, _ in icons]
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(names)
    fb.setupCharacterMap({0xE000 + i: "icon" + n for i, (n, _) in enumerate(icons)})
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for spark, mdi in icons:
        pen = TTGlyphPen(None)
        # SVG: y down from the top of the 24 x 24 box; the font: y up from the base line, which is the bottom of the box
        parse_path(paths[mdi], Cu2QuPen(TransformPen(pen, (SCALE, 0, 0, -SCALE, 0, UPM)), max_err=1.0, reverse_direction=True))
        glyphs["icon" + spark] = pen.glyph()
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({n: (UPM, 0) for n in names})
    fb.setupHorizontalHeader(ascent=UPM, descent=0)
    fb.setupNameTable({"familyName": family, "styleName": "Regular",
                       "copyright": "Material Design Icons by Pictogrammers (Apache License 2.0)"})
    fb.setupOS2(sTypoAscender=UPM, sTypoDescender=0, usWinAscent=UPM, usWinDescent=0)
    fb.setupPost()
    fb.save(out)
    print("%s: %d icons" % (out, len(icons)))


if __name__ == "__main__":
    main()
