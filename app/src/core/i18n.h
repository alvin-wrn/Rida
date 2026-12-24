/*
 * Texts of the interface. The program carries none: they come from the installed
 * language, a JSON file with these keys. The English beside each key is only the
 * source of plugins/languages/en (tools/strings.c) and is not compiled in.
 *
 * Placeholders are {0} and {1}, never printf formats: translations come from
 * other people and must not be able to break anything.
 */
#ifndef APP_I18N_H
#define APP_I18N_H

#include <stddef.h>
#include <wchar.h>

#define STRINGS(X)                                                                      \
    X(CLOSE, "Close")                                                                   \
    X(MINIMIZE, "Minimize")                                                             \
    X(MAXIMIZE, "Maximize")                                                             \
    X(RESTORE, "Restore")                                                               \
    X(LIBRARY, "Library")                                                               \
    X(READING, "Reading")                                                               \
    X(ADDONS, "Add-ons")                                                                \
    X(SETTINGS, "Settings")                                                             \
    X(BACK, "Back")                                                                     \
    X(CONTINUE, "Continue")                                                             \
    X(CANCEL, "Cancel")                                                                 \
    X(RETRY, "Try again")                                                               \
    X(LOADING, "Loading")                                                               \
    X(SETUP_WELCOME, "Welcome to R\xC4\xAB" "d\xC4\x81")                               \
    X(PLACE, "Folder of add-ons")                                                       \
    X(SETUP_PLACE, "Where do you want the add-ons?")                                    \
    X(SETUP_PLACE_HINT, "What you choose next is downloaded there.")                    \
    X(PLACE_HINT, "It is read with all its subfolders, so you can arrange it as you like, or drop an add-on in it.") \
    X(PLACE_COPY_HINT, "If you change it, what you have is copied to the new one.")     \
    X(PLACE_OTHER, "Choose another folder")                                             \
    X(PLACE_USUAL, "Use the usual one")                                                 \
    X(PLACE_USE, "Use this folder")                                                     \
    X(PLACE_FAILED, "That folder cannot be used: nothing can be written in it")         \
    X(PLACE_GONE, "The folder of add-ons was not found. The usual one is being used.")  \
    X(PLACE_AGAIN, "Read the folder again")                                             \
    X(EXTENSION_SLOW, "{0} is slowing the window down. You can turn it off in Add-ons.") \
    X(EXTENSION_SLOW_ROW, "Has held the window for {0} ms")                             \
    X(EXTENSION_STUCK, "The extension \"{0}\" does not answer.\n\nClose R\xC4\xAB" "d\xC4\x81, and open it without that extension the next time?") \
    X(EXTENSION_BLAMED, "{0} was turned off: with it, the app could not go on the last time") \
    X(SETUP_LANGUAGE,"Choose your language")                                           \
    X(SETUP_LANGUAGE_HINT, "You can change it at any time in Settings.")                \
    X(SETUP_THEME, "Choose a theme")                                                    \
    X(SETUP_THEME_HINT, "It is applied right away, so you can compare.")                \
    X(SETUP_FORMATS, "What do you read?")                                               \
    X(SETUP_FORMATS_HINT, "Pick at least one. Only what you choose is downloaded.")     \
    X(SETUP_START, "Start reading")                                                     \
    X(SETUP_AGAIN, "Something is missing")                                              \
    X(SETUP_STEP, "Step {0} of {1}")                                                    \
    X(CATALOG_LOADING, "Getting the catalog")                                           \
    X(CATALOG_ERROR, "The catalog could not be downloaded. Check your connection.")     \
    X(LIBRARY_EMPTY, "Nothing here yet")                                                \
    X(LIBRARY_EMPTY_HINT, "Add a folder with documents, or drop a file on this window.") \
    X(LIBRARY_NO_FORMATS, "Install a format in Add-ons to see your documents.")         \
    X(LIBRARY_COUNT, "{0} documents")                                                   \
    X(LIBRARY_COUNT_ONE, "1 document")                                                  \
    X(LIBRARY_SCANNING, "Looking for documents")                                        \
    X(LIBRARY_SEARCH, "Search your library")                                            \
    X(LIBRARY_NO_MATCH, "No document matches your search")                              \
    X(OPEN_FILE, "Open file")                                                           \
    X(ADD_FOLDER, "Add folder")                                                         \
    X(REMOVE_FOLDER, "Remove folder")                                                   \
    X(FOLDERS, "Library folders")                                                       \
    X(FOLDERS_HINT, "R\xC4\xAB" "d\xC4\x81 lists the documents inside and notices changes on its own.") \
    X(BROWSE_NAME, "Name") \
    X(BROWSE_MODIFIED, "Modified") \
    X(BROWSE_FREE, "{0} free") \
    X(BROWSE_FAILED, "That folder does not exist or cannot be read") \
    X(BROWSE_SEARCH, "Search in this folder") \
    X(BROWSE_TYPE, "Click to type a path") \
    X(BROWSE_UP, "Up one folder") \
    X(BROWSE_HINT, "Choose a folder to see which documents it has inside.") \
    X(BROWSE_PICK, "Choose a folder or a drive") \
    X(BROWSE_IN, "Include") \
    X(BROWSE_IN_STOP, "Stop including") \
    X(BROWSE_OUT, "Exclude") \
    X(BROWSE_OUT_STOP, "Stop excluding") \
    X(BROWSE_IS_IN, "In your library") \
    X(BROWSE_IS_OUT, "Excluded") \
    X(BROWSE_INSIDE_OUT, "Inside an excluded folder") \
    X(BROWSE_NOT_IN, "Not in your library") \
    X(PEEK_NONE, "No documents inside") \
    X(DONE, "Done") \
    X(WHOLE_PC, "The whole computer") \
    X(WHOLE_PC_HINT, "Every drive is searched. The folders of Windows and of your programs start out excluded, and you can change that below.") \
    X(WHOLE_PC_ADD, "Include the whole computer") \
    X(WHOLE_PC_STOP, "Stop including it all") \
    X(WHOLE_PC_ON, "The whole computer is in your library") \
    X(FOLDERS_IN, "Included folders") \
    X(FOLDERS_OUT, "Excluded folders") \
    X(FOLDERS_OUT_HINT, "Nothing inside them is shown, even if the folder is also included.") \
    X(FOLDER_EXCLUDE, "Exclude folder") \
    X(ASCENDING, "Ascending") \
    X(DESCENDING, "Descending") \
    X(BROWSE_FILE, "Open a document")                                                   \
    X(BROWSE_FOLDER, "Choose a folder")                                                 \
    X(BROWSE_USE, "Use this folder")                                                    \
    X(BROWSE_EMPTY, "This folder has nothing to show")                                  \
    X(THIS_PC, "This PC")                                                               \
    X(READER_EMPTY, "No document open")                                                 \
    X(READER_OPENING, "Opening")                                                        \
    X(READER_ERROR, "This document could not be opened")                                \
    X(READER_ERROR_FORMAT, "The file is damaged or is not what its name says.")         \
    X(READER_ERROR_IO, "The file could not be read. It may have been moved.")           \
    X(READER_ERROR_UNSUPPORTED, "It uses a feature, such as copy protection, that is not supported.") \
    X(READER_ERROR_OFF, "{0} can open it, but it is turned off.") \
    X(READER_ERROR_PLUGIN, "No installed format can open this kind of file.")           \
    X(READER_PASSWORD, "This document is protected. Enter its password.")               \
    X(READER_PASSWORD_HINT, "Password")                                                 \
    X(OPEN, "Open")                                                                     \
    X(CONTENTS, "Contents")                                                             \
    X(CONTENTS_FIND, "Find a title")                                                    \
    X(EXPAND_ALL, "Expand all")                                                         \
    X(COLLAPSE_ALL, "Collapse all")                                                     \
    X(NO_CONTENTS, "This document has no table of contents")                            \
    X(ZOOM_IN, "Zoom in")                                                               \
    X(ZOOM_OUT, "Zoom out")                                                             \
    X(FIT_WIDTH, "Fit width")                                                           \
    X(FIT_PAGE, "Fit page")                                                             \
    X(FULLSCREEN, "Full screen")                                                        \
    X(FIND, "Find in document")                                                         \
    X(FIND_NONE, "Not found")                                                           \
    X(FIND_COUNT, "{0} of {1}")                                                         \
    X(PREVIOUS, "Previous")                                                             \
    X(NEXT, "Next")                                                                     \
    X(COPY, "Copy")                                                                     \
    X(COPIED, "Copied")                                                                 \
    X(DOCUMENT_CHANGED, "The document changed on disk and was reloaded")                \
    X(DOCUMENT_GONE, "The document was moved or deleted")                               \
    X(FORMATS, "Formats")                                                               \
    X(THEMES, "Themes")                                                                 \
    X(LANGUAGES, "Languages")                                                           \
    X(EXTENSIONS, "Extensions")                                                         \
    X(FORMATS_HINT, "The kinds of document R\xC4\xAB" "d\xC4\x81 can read")             \
    X(THEMES_HINT, "Colours for the interface and for reading")                         \
    X(LANGUAGES_HINT, "Languages for the interface")                                    \
    X(EXTENSIONS_HINT, "New abilities made by the community")                           \
    X(ADDONS_SEARCH, "Search add-ons")                                                  \
    X(ADDONS_EMPTY, "Nothing to show")                                                  \
    X(INSTALL, "Install")                                                               \
    X(INSTALLED, "Installed")                                                           \
    X(UPDATE, "Update")                                                                 \
    X(REMOVE, "Remove")                                                                 \
    X(USE, "Use")                                                                       \
    X(IN_USE, "In use")                                                                 \
    X(ENABLED, "Enabled")                                                               \
    X(BY_AUTHOR, "by {0}")                                                              \
    X(OPENS, "Opens {0}")                                                               \
    X(EXTENSION_TRUST, "Extensions are programs: install only those you trust.")        \
    X(EXTENSION_NO_SETTINGS, "This extension has no settings")                          \
    X(EXTENSION_FAILED, "{0} could not be started")                                     \
    X(NEED_ONE_FORMAT, "Keep at least one format turned on")                            \
    X(TURN_ON, "Turn on")                                                               \
    X(TURN_OFF, "Turn off")                                                             \
    X(NEED_ONE_LANGUAGE, "This is the only language. Install another one first.")       \
    X(NEED_ONE_THEME, "This is the only theme. Install another one first.")             \
    X(INSTALL_FAILED, "{0} could not be installed")                                     \
    X(INSTALL_DAMAGED, "The download of {0} does not match the catalog and was discarded") \
    X(INSTALL_DONE, "{0} is ready")                                                     \
    X(MORE_THEMES, "More themes")                                                       \
    X(MORE_LANGUAGES, "More languages")                                                 \
    X(APPEARANCE, "Appearance")                                                         \
    X(TRANSLUCENCY, "Window")                                                           \
    X(TRANSLUCENCY_HINT, "Let what is behind show through the background. Text always stays solid.") \
    X(OPACITY, "Opacity")                                                               \
    X(BLUR, "Blur what is behind")                                                      \
    X(PERFORMANCE, "Performance") \
    X(PERFORMANCE_HINT, "What draws the interface. The change is immediate.") \
    X(RENDER_AUTO_HINT, "By your screen and power supply. Now: {0}") \
    X(GPU_SAVER, "The one that uses least power") \
    X(GPU_FAST, "The most powerful") \
    X(GPU_ONLY, "Your graphics card") \
    X(GPU_OTHER, "Another graphics card") \
    X(PROCESSOR, "Processor only") \
    X(PROCESSOR_HINT, "Without any graphics card. For drivers that give trouble.") \
    X(RIGHT_NOW, "Right now") \
    X(DRAWN_BY, "Drawn by") \
    X(POWER, "Power") \
    X(POWER_SAVING, "Battery, or saving energy") \
    X(POWER_PLUGGED, "Plugged in") \
    X(BACKGROUND_THREADS, "Threads in the background") \
    X(FRAMES, "Frames drawn / asked for") \
    X(WEB_TAB, "Web search") \
    X(WEB_ENGINE, "Search engine") \
    X(WEB_ENGINE_HINT, "Where the text you select is searched.") \
    X(WEB_OTHER, "Another") \
    X(WEB_OTHER_HINT, "A full address, with %s where the text goes") \
    X(WEB_RULES_TITLE, "Your own searches") \
    X(WEB_RULES_HINT, "Turn the selected text into a question. They appear beside the web button when you select something.") \
    X(WEB_NAME, "Name") \
    X(WEB_QUERY, "Search for") \
    X(WEB_PATTERN, "Only if it matches") \
    X(WEB_PATTERN_ANY, "Regular expression; empty, any text") \
    X(WEB_SITE, "Search engine") \
    X(WEB_SITE_USUAL, "The usual one") \
    X(WEB_AUTOMATIC, "Use it by itself when it matches") \
    X(WEB_FIRST, "Move up: the first that matches wins") \
    X(WEB_PATTERN_BAD, "That regular expression is not valid") \
    X(WEB_NO_MATCH, "Does not match") \
    X(WEB_ADD, "Add a search") \
    X(WEB_EXAMPLE_NAME, "Meaning") \
    X(WEB_EXAMPLE, "what does $1 mean?") \
    X(WEB_TRY, "Try them") \
    X(WEB_TRY_HINT, "Write a text as if you had selected it") \
    X(WEB_SYNTAX, "$1 to $9 are what the parentheses of the expression catch, and $0 is the whole text. Without an expression, $1 is the text too. For example, ^(\\w+)$ is for a single word.") \
    X(WEB_AS_IS, "As it is") \
    X(WEB_CHOOSE, "Choose how to search") \
    X(RENDER_AUTO, "Automatic")                                                         \
    X(TEXT_SIZE, "Text size")                                                           \
    X(NOTHING_TO_COPY, "There is no text to copy")                                      \
    X(TEXT_FULL, "There is no room for more text here")                                 \
    X(NOTE_HINT, "Add a note")                                                          \
    X(SEARCH_WEB, "Search the web")                                                     \
    X(READ_ALOUD, "Read aloud")                                                         \
    X(STOP_READING, "Stop reading aloud")                                               \
    X(BOOKMARKS, "Bookmarks")                                                           \
    X(BOOKMARK_ADD, "Add bookmark")                                                     \
    X(BOOKMARK_REMOVE, "Remove bookmark")                                               \
    X(BOOKMARK_ADDED, "Bookmark added")                                                 \
    X(BOOKMARK_REMOVED, "Bookmark removed")                                             \
    X(BOOKMARKS_NONE, "No bookmarks yet")                                               \
    X(BOOKMARKS_HINT, "Press Ctrl+D or the bookmark button to mark the place you are at.")\
    X(HIGHLIGHTS, "Highlights and notes")                                               \
    X(HIGHLIGHTS_NONE, "No highlights yet")                                             \
    X(HIGHLIGHTS_HINT, "Select some text and pick a colour. Click a highlight to write a note.")\
    X(COPY_ALL, "Copy all")                                                             \
    X(PAGE_N, "Page {0}")                                                               \
    X(SIDE_PANEL, "Contents and notes")                                                 \
    X(GO_BACK, "Back to where you were")                                                \
    X(CONTENTS_GUESSED, "This document has no table of contents. These headings were deduced from its text.")\
    X(FIND_NO_TEXT, "No text")                                                          \
    X(FIND_NO_TEXT_HINT, "The pages are images: there is no text to search in")         \
    X(READING_STYLE, "Reading style")                                                   \
    X(READING_STYLE_HINT, "Applies to every document. It is also at hand while reading, with Ctrl+T.")\
    X(SHEET, "Page colour")                                                             \
    X(SHEET_ORIGINAL, "Original")                                                       \
    X(SHEET_WHITE_NAME, "White")                                                        \
    X(SHEET_SEPIA_NAME, "Sepia")                                                        \
    X(SHEET_GREY_NAME, "Grey")                                                          \
    X(SHEET_NIGHT_NAME, "Night")                                                        \
    X(SHEET_SUN_NAME, "Sunlight")                                                       \
    X(SHEET_CUSTOM_NAME, "Yours")                                                       \
    X(PAPER, "Page")                                                                    \
    X(INK, "Text")                                                                      \
    X(HUE, "Hue")                                                                       \
    X(SATURATION, "Saturation")                                                         \
    X(LIGHTNESS, "Lightness")                                                           \
    X(CONTRAST, "Contrast")                                                             \
    X(LIGHT, "Light")                                                                   \
    X(BRIGHTNESS, "Brightness")                                                         \
    X(WARMTH, "Warmth")                                                                 \
    X(ARRANGEMENT, "Layout")                                                            \
    X(MOVE_SCROLL, "Scroll")                                                            \
    X(MOVE_PAGES, "Page by page")                                                       \
    X(FLOW_CONTINUOUS, "Continuous")                                                    \
    X(FLOW_SHEETS, "Separate pages")                                                    \
    X(SPREAD_SINGLE, "One page")                                                        \
    X(SPREAD_DOUBLE, "Two pages")                                                       \
    X(SPREAD_BOOK, "With cover")                                                        \
    X(LETTERING, "Text")                                                                \
    X(FONT_BOOK, "The book's own font")                                                 \
    X(FONT_SEARCH, "Search fonts")                                                      \
    X(FONT_INSTALL, "Install a font")                                                   \
    X(FONT_INSTALLED, "{0} is ready to read with")                                      \
    X(FONT_BAD, "That file is not a font that can be used")                             \
    X(LINE_HEIGHT, "Line height")                                                       \
    X(MARGINS, "Margins")                                                               \
    X(LETTER_SPACING, "Letters")                                                        \
    X(WORD_SPACING, "Words")                                                            \
    X(AS_BOOK, "Book")                                                                  \
    X(ALIGN_LEFT, "Left")                                                               \
    X(ALIGN_JUSTIFY, "Justified")                                                       \
    X(REMEMBER, "Remember where you were")                                              \
    X(REMEMBER_HINT, "Each document opens at the place you left it.")                   \
    X(STATISTICS, "Statistics")                                                         \
    X(STATISTICS_HINT, "Measures how long you read. It never leaves this computer.")    \
    X(FILE_TITLES, "Use the titles inside the files")                                   \
    X(FILE_TITLES_HINT, "Otherwise the library shows file names. The titles you write yourself always win.")\
    X(REAL_TITLES, "Skip those that are not real titles") \
    X(REAL_TITLES_HINT, "Some files bring \"Untitled\", a date or the name of a draft instead of a title. The file name is shown for them.") \
    X(SHELF_ALL_NAME, "All documents")                                                  \
    X(SHELF_READING_NAME, "Continue reading")                                           \
    X(SHELF_FAVORITES_NAME, "Favourites")                                               \
    X(SHELF_MOST_READ_NAME, "Most read")                                                \
    X(SHELF_NEW_NAME, "Recently added")                                                 \
    X(SHELF_UNREAD_NAME, "Not started")                                                 \
    X(SHELF_FORGOTTEN_NAME, "Forgotten")                                                \
    X(SHELF_FINISHED_NAME, "Finished")                                                  \
    X(SHELF_EMPTY, "No documents here")                                                 \
    X(SHELF_READING_EMPTY, "Documents you start will wait for you here.")               \
    X(SHELF_FAVORITES_EMPTY, "Point at a cover and press the star.")                    \
    X(SHELF_MOST_READ_EMPTY, "It fills up as you read.")                                \
    X(SHELF_FORGOTTEN_EMPTY, "Nothing left halfway for more than 30 days.")             \
    X(SHELF_FINISHED_EMPTY, "Documents you reach the end of will be here.")             \
    X(SORT_TITLE_NAME, "Title")                                                         \
    X(SORT_AUTHOR_NAME, "Author")                                                       \
    X(SORT_RECENT_NAME, "Opened")                                                       \
    X(SORT_ADDED_NAME, "Added")                                                         \
    X(SORT_SIZE_NAME, "Size")                                                           \
    X(DETAILS, "Details")                                                               \
    X(DETAILS_HINT, "What you write here is kept by R\xC4\xAB" "d\xC4\x81; the file is not modified. Leave a field empty to use what the file says.")\
    X(FAVORITE, "Favourite")                                                            \
    X(FAVORITE_ADD, "Add to favourites")                                                \
    X(FAVORITE_REMOVE, "Remove from favourites")                                        \
    X(FINISHED_MARK, "Finished")                                                        \
    X(READ, "Read")                                                                     \
    X(CONTINUE_READING, "Continue reading")                                             \
    X(PAGES, "Pages")                                                                   \
    X(SECTIONS, "Sections")                                                             \
    X(PARAGRAPHS, "Paragraphs")                                                         \
    X(WORDS, "Words")                                                                   \
    X(LETTERS, "Letters")                                                               \
    X(TIME_TO_READ, "Left to read, about")                                              \
    X(TIME_READ, "Time read")                                                           \
    X(LAST_OPENED, "Last opened")                                                       \
    X(ADDED_ON, "Added")                                                                \
    X(NEVER, "Never")                                                                   \
    X(COUNT_NO_TEXT, "This document has no text: its pages are images.")                \
    X(COUNT_FAILED, "This document could not be read to count its words.")              \
    X(TITLE, "Title")                                                                   \
    X(AUTHOR, "Author")                                                                 \
    X(SERIES, "Series")                                                                 \
    X(TAGS, "Tags")                                                                     \
    X(TAGS_HINT, "Separated by commas")                                                 \
    X(COMMENT, "Comment")                                                               \
    X(FILE_SECTION, "File")                                                             \
    X(RENAME, "Rename")                                                                 \
    X(RENAMED, "The file was renamed")                                                  \
    X(MOVE, "Move")                                                                     \
    X(MOVE_HERE, "Move here")                                                           \
    X(MOVED, "The file was moved")                                                      \
    X(MOVE_EXISTS, "There is already a file with that name there")                      \
    X(MOVE_IN_USE, "Another program is using the file")                                 \
    X(MOVE_DENIED, "Windows does not allow changing that file or folder")               \
    X(MOVE_FULL, "There is not enough space there")                                     \
    X(MOVE_FAILED, "The file could not be moved")                                       \
    X(NAME_INVALID, "That name cannot be used for a file")                              \
    X(SHOW_FOLDER, "Show in folder")                                                    \
    X(HOURS_MINUTES, "{0} h {1} min")                                                   \
    X(MINUTES, "{0} min")                                                               \
    X(STATS_HINT, "Only time in which you are really reading counts. It never leaves this computer.")\
    X(STATS_OFF, "Reading time is not being measured. You can turn it on in Settings.") \
    X(STATS_TODAY, "Today")                                                             \
    X(STATS_WEEK, "Last 7 days")                                                        \
    X(STATS_TOTAL, "In total")                                                          \
    X(STATS_STREAK, "Days in a row")                                                    \
    X(STATS_FINISHED, "Finished this year / ever")                                      \
    X(STATS_AVERAGE, "On an average reading day")                                       \
    X(STATS_MONTH, "Last 30 days")                                                      \
    X(CUT, "Cut") \
    X(PASTE, "Paste") \
    X(SELECT_ALL, "Select all") \
    X(SELECT, "Select") \
    X(SELECT_NONE, "Select none") \
    X(SELECTED_ONE, "1 selected") \
    X(SELECTED, "{0} selected") \
    X(UNDO, "Undo") \
    X(CREATE, "Create") \
    X(HIGHLIGHT, "Highlight") \
    X(HIGHLIGHT_EDIT, "Write a note on it") \
    X(HIGHLIGHT_REMOVE, "Remove the highlight") \
    X(HIGHLIGHT_REMOVED, "Highlight removed") \
    X(LINK_COPY, "Copy the link") \
    X(GO_FORWARD, "Forward again") \
    X(COLLECTIONS, "Collections") \
    X(COLLECTION_NEW, "New collection") \
    X(COLLECTION_ADD, "Add to a collection") \
    X(COLLECTION_REMOVE, "Take out of this collection") \
    X(COLLECTION_ADDED, "Added to {0}") \
    X(COLLECTION_LEFT, "Taken out of {0}") \
    X(COLLECTION_RENAME, "Rename the collection") \
    X(COLLECTION_TAKEN, "There is already a collection with that name") \
    X(COLLECTION_DELETE, "Delete the collection") \
    X(COLLECTION_DELETE_ASK, "Delete the collection \"{0}\"?") \
    X(COLLECTION_DELETE_HINT, "Its documents stay in the library.") \
    X(COLLECTION_EMPTY, "Right click on any document to add it here") \
    X(TYPES_ALL, "All types") \
    X(TYPES_NONE, "Nothing here with these filters") \
    X(TYPES_SHOW_ALL, "Clear the filters") \
    X(TYPE, "Type") \
    X(PROGRESS, "Progress") \
    X(SORT_BY, "Sort by") \
    X(SORT_OWN_NAME, "Order of the section") \
    X(COLLECTIONS_ALL, "All collections") \
    X(COLLECTIONS_NONE, "In no collection") \
    X(STATES_ALL, "Any status") \
    X(STATE_STARTED, "Started") \
    X(FAVORITES_ONLY, "Only favourites") \
    X(TAGS_ALL, "All tags") \
    X(VIEW_COVERS, "Covers") \
    X(VIEW_LIST, "List with details") \
    X(COLUMNS, "Columns") \
    X(COLUMNS_USUAL, "The usual ones") \
    X(KEY_DELETE, "Del") \
    X(DELETE_IT, "Delete") \
    X(DELETE_THESE, "Delete these {0}") \
    X(DELETE_ASK_ONE, "Delete \"{0}\"?") \
    X(DELETE_ASK, "Delete {0} documents?") \
    X(DELETE_FOREVER_HINT, "The file is deleted from the disk and cannot be brought back.") \
    X(DELETE_WINDOWS_HINT, "It goes to the recycle bin of Windows, and can be brought back from there.") \
    X(DELETE_FOREVER_YES, "Delete for good") \
    X(DELETE_FAILED_ONE, "1 document could not be deleted. Another program may be using it") \
    X(DELETE_FAILED, "{0} documents could not be deleted. Another program may be using them") \
    X(DELETED_ONE, "1 document deleted for good") \
    X(DELETED, "{0} documents deleted for good") \
    X(TO_WINDOWS_ONE, "1 document sent to the recycle bin of Windows") \
    X(TO_WINDOWS, "{0} documents sent to the recycle bin of Windows") \
    X(TRASHED_ONE, "1 document moved to the trash") \
    X(TRASHED, "{0} documents moved to the trash") \
    X(TRASH, "Trash") \
    X(TRASH_EMPTY, "Empty the trash") \
    X(TRASH_RESTORE, "Restore") \
    X(TRASH_IS_EMPTY, "The trash is empty") \
    X(TRASH_HINT, "The files stay in their folders until you empty the trash.") \
    X(TRASH_HINT_DAYS, "The files stay in their folders until you empty the trash, or for {0} days.") \
    X(TRASH_AUTO, "Empty it by itself") \
    X(TRASH_AUTO_HINT, "Documents that have been in the trash that long are deleted from the disk without asking.") \
    X(DAYS, "{0} days") \
    X(DELETE_SETTINGS, "Deleting documents") \
    X(DELETE_SETTINGS_HINT, "What happens when you delete a document from the library. Your marks and notes are kept in any case.") \
    X(DELETE_TO_TRASH, "Move it to the trash of this app") \
    X(DELETE_TO_TRASH_HINT, "It leaves the library, but the file is not touched until you empty the trash.") \
    X(DELETE_TO_WINDOWS, "Send it to the recycle bin of Windows") \
    X(DELETE_TO_WINDOWS_HINT, "The file goes there at once.") \
    X(DELETE_AT_ONCE, "Delete it for good") \
    X(DELETE_AT_ONCE_HINT, "The file is deleted from the disk, after asking you.") \
    X(UPDATES, "New versions") \
    X(UPDATES_LOOK, "Look for new versions of the add-ons") \
    X(UPDATES_LOOK_HINT, "When the app opens, and once a day. Only the public list of add-ons is downloaded; nothing about you is sent.") \
    X(UPDATES_AUTO, "Install them by themselves") \
    X(UPDATES_AUTO_HINT, "When the app opens. If you turn it off, you are told and you decide.") \
    X(UPDATES_FOUND_ONE, "1 add-on has a new version") \
    X(UPDATES_FOUND, "{0} add-ons have new versions") \
    X(UPDATES_SEE, "See") \
    X(UPDATES_FAILED, "Some add-ons could not be updated") \
    X(UPDATE_ALL, "Update all") \
    X(UPDATING, "Updating the add-ons") \
    X(UPDATED, "Updated: {0}") \
    X(PROGRAM_PRESENT, "You have {0}.") \
    X(PROGRAM_LOOK_NOW, "Look now") \
    X(PROGRAM_LOOKING_TEXT, "Looking for a new version") \
    X(PROGRAM_LATEST_TEXT, "You have the latest version") \
    X(PROGRAM_NO_ANSWER_TEXT, "It could not be found out if there is a new version") \
    X(PROGRAM_FOUND_TEXT, "R\xC4\xAB" "d\xC4\x81 {0} is out") \
    X(PROGRAM_GETTING_TEXT, "Downloading R\xC4\xAB" "d\xC4\x81 {0}") \
    X(PROGRAM_FAILED_TEXT, "R\xC4\xAB" "d\xC4\x81 {0} could not be downloaded") \
    X(PROGRAM_CLOSED_HINT, "Its folder cannot be written: download it and put it in place of the present one.") \
    X(PROGRAM_BY_HAND, "Download it") \
    X(PROGRAM_READY_TEXT, "R\xC4\xAB" "d\xC4\x81 {0} is ready") \
    X(PROGRAM_READY_HINT, "It will be used the next time you open it.") \
    X(PROGRAM_RESTART, "Restart now") \
    X(PROGRAM_NEWS, "What is new") \
    X(PROGRAM_UPDATED, "R\xC4\xAB" "d\xC4\x81 is now {0}") \
    X(PROGRAM_LOOK, "Look for new versions of R\xC4\xAB" "d\xC4\x81") \
    X(PROGRAM_LOOK_HINT, "When it opens, and once a day. Only a public file of its page on GitHub is read; nothing about you is sent.") \
    X(PROGRAM_AUTO, "Install them by themselves") \
    X(PROGRAM_AUTO_HINT, "Without interrupting you: the new one is used from the next time. If you turn it off, you are told and you decide.") \
    X(UI_FONT, "Font of the interface") \
    X(UI_FONT_HINT, "For menus, lists and buttons. Documents keep their own.") \
    X(UI_FONT_USUAL, "The usual one") \
    X(UI_FONT_BAD, "That font has no letters for the interface") \
    X(UI_FONT_READY, "{0} is now the font of the interface") \
    X(AI_MODE, "AI Mode") \
    X(AI_HINT, "Read in the company of the AI agent that you already use.") \
    X(AI_IS_OFF, "Off. No program can see anything.") \
    X(AI_WAITING, "On. No agent has asked yet.") \
    X(AI_WITH, "On. The last to ask was {0}.") \
    X(AI_SEES, "What it can see") \
    X(AI_SEES_PAGE, "The document, the page, what is on the screen, and the text you select with its paragraph.") \
    X(AI_SEES_POINTER, "What you point at with the mouse, as text or as a picture. It works with scanned books too: just say \"this part here\".") \
    X(AI_SEES_LIBRARY, "Your library, as you have it on the screen, and how far you are in each document.") \
    X(AI_CANNOT, "It can never change your documents or your own notes, nor open or delete anything.") \
    X(AI_PRIVACY, "Bear in mind") \
    X(AI_PRIVACY_TEXT, "This app sends nothing to the internet: it only answers programs in this computer that have the password. But what your agent reads may go to the servers of its company, under its terms. While it is on, a mark at the top reminds you, and it glows when something is read. The conversations are kept in this computer, apart from your notes.") \
    X(AI_CONNECT, "Another way to connect: MCP") \
    X(AI_CONNECT_HINT, "For programs that support local MCP servers. Once is enough, without a password, and both modes work.") \
    X(AI_COPY_COMMAND, "Copy the command") \
    X(AI_COMMAND_HINT, "For Claude Code: paste it in a terminal.") \
    X(AI_COPY_JSON, "Copy the configuration") \
    X(AI_JSON_HINT, "For Claude Desktop and others: add it to their file of MCP servers.") \
    X(AI_TIP, "AI Mode is on: an agent can see what you read") \
    X(AI_TIP_WITH, "{0} is reading along") \
    X(AI_LEVEL_OFF, "Off") \
    X(AI_LEVEL_LOOK, "Look only") \
    X(AI_LEVEL_PART, "Take part") \
    X(AI_LOOK_TEXT, "Your agent sees what you read, and you talk in its own window. Hold Alt and drag over the page to show it a part.") \
    X(AI_PART_TEXT, "As well as seeing it, your agent can highlight, leave notes, read aloud and answer you here, on the page. Select a text, or hold Alt and drag over a part, and ask.") \
    X(AI_PROMPT, "Give this to your agent") \
    X(AI_PROMPT_HINT, "Copy it and paste it in the chat of your agent: it says all that it needs to know. It works with any that can use a terminal in this computer.") \
    X(AI_COPY_PROMPT, "Copy the prompt") \
    X(AGENT_CANNOT_CONNECT, "If your agent says that it cannot connect, its terminal has no network, as in ChatGPT and Codex. Connect it by MCP, below: that way it works. Or tell it: \"make the request outside the sandbox\", with its permissions in \"Ask for approval\", so that it can ask you.") \
    X(COPY_FOR_CHATGPT, "Copy for ChatGPT and Codex") \
    X(FOR_CHATGPT_HINT, "For the ChatGPT app and Codex: add it at the end of the file config.toml, in the folder .codex of your user, and open the program again.") \
    X(AI_NO_PORT, "The internal server is starting, or no port is free.") \
    X(AI_RENEW, "New password") \
    X(AI_RENEW_TEXT, "The agents that are connected with this one will no longer be able to enter. You will have to give them the new prompt.") \
    X(AI_RENEWED, "The password is a new one") \
    X(AI_PROMPT_LOOK, "Keep me company while I read. I am using R\xC4\xAB" "d\xC4\x81, a document reader that lets you see what I have in front of me.\n\nAddress: {0}\nPassword: {1}\n\nBefore anything else, make a GET request to that address with these two headers:\nAuthorization: Bearer {1}\nAgent: your name\n\nThe answer explains what is expected of you, how to look and what I am reading now. From then on, look again before answering each of my questions, because I will have moved, and answer me in this chat.\n\nIt is a server inside my own computer: use a tool that can make HTTP requests there, such as curl in a terminal. If it cannot connect, the server is not off: your terminal is isolated from the network. Run the request outside the sandbox, or ask me for the permission to do it. Do not send the password anywhere else.") \
    X(AI_PROMPT_PART, "Keep me company while I read, and take part. I am using R\xC4\xAB" "d\xC4\x81, a document reader where you can see what I have in front of me, highlight, leave notes and answer me on the page itself.\n\nAddress: {0}\nPassword: {1}\n\nBefore anything else, make a GET request to that address with these two headers:\nAuthorization: Bearer {1}\nAgent: your name\n\nThe answer explains what is expected of you, all that you can do and what I am reading now. Then stay listening: call `listen` again and again, answer each question there with `reply`, on the page and not in this chat, and listen again. Go on like that, without asking me whether to continue, until I tell you to stop.\n\nIt is a server inside my own computer: use a tool that can make HTTP requests there, such as curl in a terminal. If it cannot connect, the server is not off: your terminal is isolated from the network. Run the request outside the sandbox, or ask me for the permission to do it. Do not send the password anywhere else.") \
    X(AI_ALLOW, "What you let it do") \
    X(AI_FIRST, "Speak first") \
    X(AI_FIRST_HINT, "It may leave a note when it thinks that something deserves it. Otherwise it is asked to wait for your questions.") \
    X(AI_TURN, "Take you to a place") \
    X(AI_TURN_HINT, "You can always go back with the button of the lower bar.") \
    X(AI_VOICE, "Read aloud") \
    X(AI_VOICE_HINT, "With the voice of Windows. Escape makes it stop.") \
    X(AI_NOTES, "Your notes") \
    X(AI_NOTES_HINT, "What you have highlighted, written and bookmarked in the open document.") \
    X(AI_LIBRARY, "Your library") \
    X(AI_AGENT, "Agent") \
    X(AI_YOU, "You") \
    X(AI_ASK, "Ask") \
    X(AI_ASK_THIS, "Ask about this") \
    X(AI_ASK_REGION, "Ask about a part of the page") \
    X(AI_SHOW_REGION, "Show a part of the page to your agent") \
    X(AI_ASK_PAGE, "Ask about this page") \
    X(AI_FRAMED, "Your agent can see it: ask in its chat") \
    X(AI_ASK_HINT, "Ask your agent") \
    X(AI_ANSWER_HINT, "Answer") \
    X(AI_SEND, "Send") \
    X(AI_EXPLAIN, "Explain this to me") \
    X(AI_SUMMARIZE, "Summarize it") \
    X(AI_TRANSLATE, "Translate it") \
    X(AI_EXAMPLE, "Give me an example") \
    X(AI_STATE_LISTENING, "Listening") \
    X(AI_STATE_THINKING, "Working on it") \
    X(AI_STATE_AWAY, "Not listening") \
    X(AI_STATE_NONE, "No agent has connected yet") \
    X(AI_STATE_OFF, "Agents cannot take part now") \
    X(THINKING, "Thinking") \
    X(ONLY_FOLLOWING_YOU, "Following you, without listening to questions") \
    X(NOT_SEEN_YET, "It has not seen this yet: it will when it listens again.") \
    X(SEEN_WITHOUT_ANSWER, "It saw this and has not answered. Tell it in its chat to go on listening.") \
    X(AI_WROTE, "{0} has written in this document") \
    X(AI_WROTE_PAGE, "{0} has written on page {1}") \
    X(AI_SEE, "See") \
    X(AI_SPEAKING, "Your agent is reading aloud") \
    X(AI_KEEP, "Keep it as a highlight of mine") \
    X(AI_KEPT, "It is now among your highlights") \
    X(AI_REMOVED, "Conversation removed") \
    X(AI_TALKS, "Conversations with your agent") \
    X(AI_TALKS_NONE, "No conversations") \
    X(AI_TALKS_HINT, "Select a text and press the star, or hold Alt and drag over a part of the page. What your agent marks will be here too.") \
    X(AI_REGION, "A part of the page") \
    X(AI_PAGE, "The page") \
    X(AI_CLEAR, "Remove what agents have marked") \
    X(AI_CLEAR_TEXT, "In this document. The conversations where you have written stay, and so do your own notes. It cannot be undone.") \
    X(FORMULA_UNKNOWN, "{0} is not known here: check this formula. Click to copy its LaTeX") \
    X(FORMULA_BROKEN, "This formula is not complete or not valid: its LaTeX is shown. Click to copy it") \
    X(ABOUT, "About")                                                                  \
    X(ABOUT_TEXT, "R\xC4\xAB" "d\xC4\x81 {0}. Free software under the MIT licence.") \
    X(DEFAULTS, "Default reader") \
    X(DEFAULTS_HINT, "To open your documents with R\xC4\xAB" "d\xC4\x81 when you double-click them. Windows only lets you make that choice yourself: this adds R\xC4\xAB" "d\xC4\x81 to its list and opens the page where you choose.") \
    X(DEFAULTS_CHOOSE, "Choose in Windows") \
    X(DEFAULTS_FORGET, "Remove from the list of Windows") \
    X(DEFAULTS_NONE, "No program") \
    X(DEFAULTS_FAILED, "Windows did not allow it") \
    X(ABOUT_WHAT, "A light document reader for Windows, written in C without dependencies: EPUB, PDF, DjVu, Word, Markdown and HTML, alone or in the company of your own AI agent.") \
    X(ABOUT_PRIVATE, "Without accounts or advertising, and nothing about you is sent.") \
    X(ABOUT_CODE, "Source code") \
    X(ABOUT_CODE_HINT, "All of it is public, on GitHub, with the guides to make add-ons.") \
    X(ABOUT_ISSUES, "Report a problem or suggest something") \
    X(ABOUT_ISSUES_HINT, "It opens the page for it on GitHub.") \
    X(ABOUT_SUPPORT, "Support the project") \
    X(ABOUT_SUPPORT_HINT, "R\xC4\xAB" "d\xC4\x81 is free, and nothing in it is kept for those who pay. If you find it useful, you can support its development on Patreon.") \
    X(ABOUT_PATREON, "Support on Patreon")

typedef enum StringId {
#define X(id, en) STR_##id,
    STRINGS(X)
#undef X
    STR_COUNT
} StringId;

#define T(id) tr(STR_##id)
const char *tr(StringId id);
/* Replaces {0} and {1}. */
const char *tr_fill(char *buf, size_t size, const char *text, const char *a0, const char *a1);

const char *i18n_language(void); /* "en"; "" before one is chosen */
int i18n_missing(void);          /* texts the present language lacks */
int i18n_load(const char *id, const wchar_t *file);
int i18n_load_text(const char *id, const char *json, size_t n);

#endif
