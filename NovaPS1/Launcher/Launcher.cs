using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using Microsoft.Win32;
using Forms = System.Windows.Forms;

namespace NovaLauncher
{
    [DataContract]
    internal sealed class Game
    {
        [DataMember] public string Path;
        [DataMember] public string Title;
        [DataMember] public string Cover;
        [DataMember] public bool Favorite;
    }

    [DataContract]
    internal sealed class Library
    {
        [DataMember] public string BiosPath;
        [DataMember(EmitDefaultValue = false)] public string Language;
        [DataMember(EmitDefaultValue = false)] public int[] KeyBindings;
        [DataMember] public List<Game> Games = new List<Game>();

        internal string GetBiosPath(string launcherDirectory)
        {
            if (!String.IsNullOrEmpty(BiosPath)) return BiosPath;
            string bundled = System.IO.Path.Combine(launcherDirectory, "NovaPS1", "Launcher", "bios", "SCPH1001.BIN");
            return File.Exists(bundled) ? bundled : null;
        }

        public bool Add(string path)
        {
            string fullPath = System.IO.Path.GetFullPath(path);
            if (Games.Any(g => String.Equals(g.Path, fullPath, StringComparison.OrdinalIgnoreCase)))
                return false;
            Games.Add(new Game { Path = fullPath, Title = System.IO.Path.GetFileNameWithoutExtension(fullPath) });
            return true;
        }
    }

    internal static class InputBindings
    {
        internal static readonly string[] Names = {
            "Up", "Down", "Left", "Right", "Cross", "Circle", "Square", "Triangle",
            "L1", "R1", "L2", "R2", "Start", "Select", "L3", "R3"
        };
        internal static int[] Defaults()
        {
            return new[] { 0x26, 0x28, 0x25, 0x27, 0x58, 0x43, 0x56, 0x54,
                           0x51, 0x57, 0x41, 0x53, 0x0D, 0x10, 0x4C, 0x4E };
        }
        internal static bool ValidKey(int key)
        {
            return key == 0x08 || key == 0x09 || key == 0x0D || key == 0x10 || key == 0x11 ||
                (key >= 0x20 && key <= 0x28) || key == 0x2D || key == 0x2E ||
                (key >= 0x30 && key <= 0x5A) || (key >= 0x60 && key <= 0x6F) ||
                (key >= 0x70 && key <= 0x7B && key != 0x77 && key != 0x79) ||
                (key >= 0xBA && key <= 0xC0) || (key >= 0xDB && key <= 0xDE);
        }
        internal static bool Valid(int[] keys)
        {
            return keys != null && keys.Length == Names.Length &&
                   keys.All(ValidKey) && keys.Distinct().Count() == keys.Length;
        }
    }

    internal static class FolderImporter
    {
        internal static List<string> FindGames(string folder)
        {
            var files = new List<string>();
            var pending = new Stack<string>();
            pending.Push(System.IO.Path.GetFullPath(folder));
            while (pending.Count != 0)
            {
                string directory = pending.Pop();
                files.AddRange(Directory.EnumerateFiles(directory));
                foreach (string child in Directory.EnumerateDirectories(directory))
                    if ((File.GetAttributes(child) & FileAttributes.ReparsePoint) == 0) pending.Push(child);
            }
            var cues = files.Where(p => String.Equals(System.IO.Path.GetExtension(p), ".cue", StringComparison.OrdinalIgnoreCase)).ToList();
            var referenced = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var pattern = new Regex("^\\s*FILE\\s+(?:\"([^\"]+)\"|(\\S+))", RegexOptions.IgnoreCase);
            foreach (string cue in cues)
            {
                foreach (string line in File.ReadLines(cue))
                {
                    Match match = pattern.Match(line);
                    if (!match.Success) continue;
                    string name = match.Groups[1].Success ? match.Groups[1].Value : match.Groups[2].Value;
                    referenced.Add(System.IO.Path.GetFullPath(System.IO.Path.Combine(System.IO.Path.GetDirectoryName(cue), name)));
                }
            }
            var result = new List<string>(cues);
            foreach (string file in files)
            {
                string extension = System.IO.Path.GetExtension(file);
                if (String.Equals(extension, ".bin", StringComparison.OrdinalIgnoreCase) && !referenced.Contains(file))
                    result.Add(file);
                else if (String.Equals(extension, ".exe", StringComparison.OrdinalIgnoreCase))
                {
                    var header = new byte[8];
                    using (var stream = File.OpenRead(file))
                        if (stream.Read(header, 0, header.Length) == header.Length &&
                            Encoding.ASCII.GetString(header) == "PS-X EXE") result.Add(file);
                }
            }
            result.Sort(StringComparer.OrdinalIgnoreCase);
            return result;
        }
    }

    internal sealed class LibraryStore
    {
        private readonly string filePath;
        private readonly DataContractJsonSerializer serializer = new DataContractJsonSerializer(typeof(Library));

        public LibraryStore(string filePath) { this.filePath = filePath; }

        public Library Load()
        {
            if (!File.Exists(filePath))
                return new Library();
            using (var stream = File.OpenRead(filePath))
            {
                var library = serializer.ReadObject(stream) as Library;
                if (library == null || library.Games == null ||
                    library.Games.Any(g => g == null || String.IsNullOrWhiteSpace(g.Path) || String.IsNullOrWhiteSpace(g.Title)))
                    throw new InvalidDataException("Файл библиотеки имеет неверный формат.");
                if ((library.Language != null && library.Language != "ru" && library.Language != "en") ||
                    (library.KeyBindings != null && !InputBindings.Valid(library.KeyBindings)))
                    throw new InvalidDataException("Файл настроек языка или клавиш имеет неверный формат.");
                return library;
            }
        }

        public void Save(Library library)
        {
            string directory = System.IO.Path.GetDirectoryName(filePath);
            Directory.CreateDirectory(directory);
            string temporary = filePath + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    serializer.WriteObject(stream, library);
                    stream.Flush(true);
                }
                if (File.Exists(filePath))
                    File.Replace(temporary, filePath, null);
                else
                    File.Move(temporary, filePath);
            }
            finally
            {
                if (File.Exists(temporary))
                    File.Delete(temporary);
            }
        }
    }

    internal sealed class Launcher
    {
        private readonly Window window;
        private readonly LibraryStore store;
        private readonly Library library;
        private Game selected;
        private string filter = "all";

        private T Element<T>(string name) where T : FrameworkElement
        {
            var element = window.FindName(name) as T;
            if (element == null) throw new InvalidOperationException("Не найден элемент интерфейса: " + name);
            return element;
        }

        public Launcher() : this(System.IO.Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NovaPS1", "library.json"))
        {
        }

        internal Launcher(string path)
        {
            store = new LibraryStore(path);
            library = store.Load();

            using (var stream = typeof(Launcher).Assembly.GetManifestResourceStream("NovaLauncher.Launcher.xaml"))
            {
                if (stream == null) throw new InvalidOperationException("Не найден интерфейс лаунчера.");
                window = (Window)XamlReader.Load(stream);
            }
            window.Width = Math.Min(window.Width, SystemParameters.WorkArea.Width);
            window.Height = Math.Min(window.Height, SystemParameters.WorkArea.Height);

            Element<Button>("CloseButton").Click += (s, e) => window.Close();
            Element<Button>("MinimizeButton").Click += (s, e) => window.WindowState = WindowState.Minimized;
            Element<Button>("MaximizeButton").Click += (s, e) =>
                window.WindowState = window.WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
            Element<Grid>("TitleDrag").MouseLeftButtonDown += (s, e) =>
            {
                if (e.ClickCount == 2)
                    window.WindowState = window.WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
                else if (e.ButtonState == MouseButtonState.Pressed)
                    window.DragMove();
            };
            Element<Button>("AllButton").Click += (s, e) => SetFilter("all");
            Element<Button>("FavoritesButton").Click += (s, e) => SetFilter("favorites");
            Element<Button>("MissingButton").Click += (s, e) => SetFilter("missing");
            Element<Button>("BiosButton").Click += (s, e) => Guard(ShowBiosSettings);
            Element<Button>("AddButton").Click += (s, e) => Guard(AddGames);
            Element<Button>("ImportFolderButton").Click += (s, e) => Guard(ImportFolder);
            Element<Button>("LanguageButton").Click += (s, e) => Guard(() =>
            {
                library.Language = library.Language == "en" ? "ru" : "en";
                Save();
                ApplyLanguage();
                Refresh();
            });
            Element<Button>("PlayButton").Click += (s, e) => Guard(PlayGame);
            Element<Button>("FavoriteButton").Click += (s, e) => Guard(ToggleFavorite);
            Element<Button>("CoverButton").Click += (s, e) => Guard(ChooseCover);
            Element<Button>("RemoveButton").Click += (s, e) => Guard(RemoveGame);
            Element<TextBox>("SearchBox").TextChanged += (s, e) =>
            {
                Element<TextBlock>("SearchPlaceholder").Visibility =
                    String.IsNullOrEmpty(Element<TextBox>("SearchBox").Text) ? Visibility.Visible : Visibility.Collapsed;
                Guard(RefreshGrid);
            };
            selected = library.Games.FirstOrDefault();
            ApplyLanguage();
            Refresh();
        }

        public void Run() { new Application().Run(window); }
        internal Window Window { get { return window; } }

        private void Guard(Action action)
        {
            try { action(); }
            catch (Exception ex)
            {
                if (!(ex is IOException || ex is UnauthorizedAccessException ||
                      ex is SerializationException || ex is System.Xml.XmlException ||
                      ex is ArgumentException || ex is NotSupportedException || ex is FileFormatException ||
                      ex is Win32Exception))
                    throw;
                MessageBox.Show(window, ex.Message, T("NOVA — ошибка", "NOVA — error"), MessageBoxButton.OK, MessageBoxImage.Error);
                Element<TextBlock>("StatusText").Text = T("Операция не выполнена или изменения не сохранены. ", "Operation failed or changes were not saved. ") + ex.Message;
            }
        }

        private void Save() { store.Save(library); }
        private string T(string russian, string english) { return library.Language == "en" ? english : russian; }

        private void ApplyLanguage()
        {
            Element<TextBlock>("TitleLibrary").Text = T("БИБЛИОТЕКА", "LIBRARY");
            Element<TextBlock>("CollectionLabel").Text = T("КОЛЛЕКЦИЯ", "COLLECTION");
            Element<TextBlock>("SystemLabel").Text = T("СИСТЕМА", "SYSTEM");
            Element<TextBlock>("VersionLabel").Text = T("Экспериментальная версия", "Experimental version");
            Element<TextBlock>("MyCollectionLabel").Text = T("МОЯ КОЛЛЕКЦИЯ", "MY COLLECTION");
            Element<TextBlock>("LibraryLabel").Text = T("Библиотека", "Library");
            Element<TextBlock>("SearchPlaceholder").Text = T("Поиск по библиотеке", "Search library");
            Element<TextBox>("SearchBox").ToolTip = T("Поиск по названию", "Search by title");
            Element<Button>("AllButton").Content = T("◈    Все игры", "◈    All games");
            Element<Button>("FavoritesButton").Content = T("☆    Избранное", "☆    Favorites");
            Element<Button>("MissingButton").Content = T("○    Файл не найден", "○    Missing files");
            Element<Button>("ImportFolderButton").Content = T("＋    Импорт папки", "＋    Import folder");
            Element<Button>("BiosButton").Content = T("▣    BIOS и настройки", "▣    BIOS & settings");
            Element<Button>("AddButton").Content = T("+  ДОБАВИТЬ ИГРУ", "+  ADD GAME");
            Element<Button>("PlayButton").Content = T("▶  ЗАПУСТИТЬ (ТЕСТ)", "▶  PLAY (TEST)");
            Element<Button>("PlayButton").ToolTip = T("Экспериментальный запуск: совместимость и скорость не гарантируются", "Experimental: compatibility and speed are not guaranteed");
            Element<Button>("CoverButton").Content = T("ОБЛОЖКА", "COVER");
            Element<Button>("RemoveButton").Content = T("УДАЛИТЬ", "REMOVE");
            Element<Button>("LanguageButton").Content = T("RU / EN", "EN / RU");
            Status(T("Экспериментальная версия: игры могут работать неправильно или не запускаться.", "Experimental version: games may not work correctly or start."));
        }

        private void SetFilter(string value)
        {
            filter = value;
            foreach (string name in new[] { "AllButton", "FavoritesButton", "MissingButton" })
            {
                bool active = (value == "all" && name == "AllButton") ||
                              (value == "favorites" && name == "FavoritesButton") ||
                              (value == "missing" && name == "MissingButton");
                var button = Element<Button>(name);
                button.Background = Brush(active ? "#253142" : "Transparent");
                button.Foreground = Brush(active ? "#FFFFFF" : "#ABB6C5");
            }
            Guard(RefreshGrid);
        }

        private static Brush Brush(string value)
        {
            return (Brush)new BrushConverter().ConvertFromString(value);
        }

        private void AddGames()
        {
            var dialog = new OpenFileDialog
            {
                Title = T("Добавить игры в библиотеку", "Add games to library"),
                Filter = T("Образы и программы PS1", "PS1 images and programs") + " (*.cue;*.bin;*.exe)|*.cue;*.bin;*.exe",
                Multiselect = true,
                CheckFileExists = true
            };
            if (dialog.ShowDialog(window) != true) return;
            AddPaths(dialog.FileNames);
        }

        private void ImportFolder()
        {
            using (var dialog = new Forms.FolderBrowserDialog())
            {
                dialog.Description = T("Выберите папку с играми PS1 (подпапки тоже будут просмотрены).", "Choose a PS1 games folder (subfolders will also be scanned).");
                if (dialog.ShowDialog() != Forms.DialogResult.OK) return;
                AddPaths(FolderImporter.FindGames(dialog.SelectedPath));
            }
        }

        private void AddPaths(IEnumerable<string> paths)
        {
            int added = 0;
            foreach (string path in paths)
                if (library.Add(path)) { selected = library.Games.Last(); added++; }
            if (added > 0) Save();
            filter = "all";
            Element<TextBox>("SearchBox").Text = "";
            SetFilter("all");
            Refresh();
            Status(added > 0 ? T("Добавлено игр: ", "Games added: ") + added + T(". Файлы не копируются.", ". Files are not copied.")
                             : T("Новые поддерживаемые игры не найдены.", "No new supported games found."));
        }

        internal static ProcessStartInfo CreateGameStartInfo(string launcherDirectory, string biosPath, string gamePath, int[] keys = null, string language = "ru")
        {
            string core = System.IO.Path.GetFullPath(System.IO.Path.Combine(launcherDirectory, "NovaPS1", "build", "bin", "nova-ps1.exe"));
            bool english = language == "en";
            if (!File.Exists(core)) throw new FileNotFoundException(english ? "Emulator core not found. Build NovaPS1 with CMake." : "Не найдено ядро эмулятора. Соберите NovaPS1 через CMake.", core);
            if (String.IsNullOrWhiteSpace(biosPath) || !File.Exists(biosPath))
                throw new FileNotFoundException(english ? "Select an existing BIOS file in settings." : "Выберите существующий файл BIOS в настройках.");
            if (new FileInfo(biosPath).Length != 512 * 1024)
                throw new InvalidDataException(english ? "BIOS must be 512 KB." : "Размер BIOS должен составлять 512 КБ.");
            if (String.IsNullOrWhiteSpace(gamePath) || !File.Exists(gamePath))
                throw new FileNotFoundException(english ? "Game file not found." : "Файл игры не найден.");
            string extension = System.IO.Path.GetExtension(gamePath);
            if (!new[] { ".cue", ".bin", ".exe" }.Contains(extension, StringComparer.OrdinalIgnoreCase))
                throw new NotSupportedException(english ? "Experimental launch supports CUE, BIN and PS-X EXE; ISO is not supported." : "Для экспериментального запуска поддерживаются CUE, BIN и PS-X EXE; ISO пока не поддерживается.");
            if (keys != null && !InputBindings.Valid(keys))
                throw new InvalidDataException(english ? "Invalid key bindings." : "Неверные назначения клавиш.");
            return new ProcessStartInfo
            {
                FileName = core,
                Arguments = "--video " + (keys == null ? "" : "--keys " + String.Join(",", keys.Select(k => k.ToString()).ToArray()) + " ") + "\"" + biosPath + "\" \"" + gamePath + "\"",
                WorkingDirectory = System.IO.Path.GetDirectoryName(core),
                UseShellExecute = false
            };
        }

        private void PlayGame()
        {
            if (selected == null) return;
            ProcessStartInfo start = CreateGameStartInfo(AppDomain.CurrentDomain.BaseDirectory,
                library.GetBiosPath(AppDomain.CurrentDomain.BaseDirectory), selected.Path, library.KeyBindings, library.Language);
            if (MessageBox.Show(window,
                T("Ядро находится в разработке: игра может работать неправильно, без звука или зависнуть. Продолжить?", "The core is under development: the game may malfunction, have no sound or freeze. Continue?"),
                T("Экспериментальный запуск", "Experimental launch"), MessageBoxButton.YesNo, MessageBoxImage.Warning) != MessageBoxResult.Yes) return;
            Process process = Process.Start(start);
            if (process == null) throw new InvalidOperationException(T("Не удалось запустить ядро эмулятора.", "Could not start the emulator core."));
            process.Dispose();
            Status(T("Ядро запущено в экспериментальном режиме.", "Core launched in experimental mode."));
        }

        private void ToggleFavorite()
        {
            if (selected == null) return;
            selected.Favorite = !selected.Favorite;
            Save();
            Refresh();
            Status(selected.Favorite ? T("Игра добавлена в избранное.", "Added to favorites.") : T("Игра удалена из избранного.", "Removed from favorites."));
        }

        private void RemoveGame()
        {
            if (selected == null) return;
            var result = MessageBox.Show(window,
                T("Удалить «" + selected.Title + "» из библиотеки?\nФайл игры не будет удалён.", "Remove \"" + selected.Title + "\" from the library?\nThe game file will not be deleted."),
                T("Удаление из библиотеки", "Remove from library"), MessageBoxButton.YesNo, MessageBoxImage.Question);
            if (result != MessageBoxResult.Yes) return;
            library.Games.Remove(selected);
            selected = library.Games.FirstOrDefault();
            Save();
            Refresh();
            Status(T("Игра удалена из библиотеки. Файл игры не изменён.", "Removed from library. The game file was not changed."));
        }

        private static BitmapImage LoadImage(string path)
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.UriSource = new Uri(path, UriKind.Absolute);
            image.DecodePixelWidth = 640;
            image.EndInit();
            image.Freeze();
            return image;
        }

        private void ChooseCover()
        {
            if (selected == null) return;
            var dialog = new OpenFileDialog
            {
                Title = T("Выбрать обложку", "Choose cover"),
                Filter = T("Изображения", "Images") + " (*.jpg;*.jpeg;*.png;*.bmp)|*.jpg;*.jpeg;*.png;*.bmp",
                CheckFileExists = true
            };
            if (dialog.ShowDialog(window) != true) return;
            LoadImage(dialog.FileName);
            selected.Cover = dialog.FileName;
            Save();
            Refresh();
            Status(T("Обложка добавлена. Исходный файл изображения не копируется.", "Cover added. The image file is not copied."));
        }

        private void ShowBiosSettings()
        {
            var dialog = new Window
            {
                Owner = window, Title = T("BIOS и настройки", "BIOS and settings"), Width = 620, Height = 720,
                MinWidth = 500, MinHeight = 360, WindowStartupLocation = WindowStartupLocation.CenterOwner,
                Background = Brush("#151D2A"), Foreground = Brush("#EFF4F9"), FontFamily = new FontFamily("Segoe UI"),
                ResizeMode = ResizeMode.CanResize
            };
            var buttonStyle = new Style(typeof(Button));
            buttonStyle.Setters.Add(new Setter(Control.BackgroundProperty, Brush("#253142")));
            buttonStyle.Setters.Add(new Setter(Control.ForegroundProperty, Brush("#EFF4F9")));
            buttonStyle.Setters.Add(new Setter(Control.BorderBrushProperty, Brush("#526579")));
            dialog.Resources.Add(typeof(Button), buttonStyle);
            var panel = new StackPanel { Margin = new Thickness(26) };
            panel.Children.Add(new TextBlock { Text = "BIOS PLAYSTATION", FontSize = 11, FontWeight = FontWeights.Bold, Foreground = Brush("#75CBE7") });
            panel.Children.Add(new TextBlock { Text = T("Укажите свой дамп BIOS размером 512 КБ.", "Select your own 512 KB BIOS dump."), Margin = new Thickness(0, 10, 0, 6), FontSize = 13 });
            var bios = new TextBox { Text = library.GetBiosPath(AppDomain.CurrentDomain.BaseDirectory) ?? "", IsReadOnly = true, Padding = new Thickness(8), Margin = new Thickness(0, 0, 0, 12) };
            panel.Children.Add(bios);
            var actions = new StackPanel { Orientation = Orientation.Horizontal };
            var choose = new Button { Content = T("ВЫБРАТЬ BIOS", "SELECT BIOS"), Padding = new Thickness(12, 8, 12, 8), Margin = new Thickness(0, 0, 8, 0) };
            var clear = new Button { Content = T("ПО УМОЛЧАНИЮ", "DEFAULT"), Padding = new Thickness(12, 8, 12, 8) };
            actions.Children.Add(choose);
            actions.Children.Add(clear);
            panel.Children.Add(actions);
            panel.Children.Add(new TextBlock
            {
                Text = T("Используется ваш локальный BIOS или выбранный вами файл. Запуск игр экспериментальный.", "Uses your local BIOS or the file you select. Game launching is experimental."),
                Foreground = Brush("#A0AFC0"), TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 16, 0, 0)
            });
            choose.Click += (s, e) => Guard(() =>
            {
                var picker = new OpenFileDialog { Title = T("Выбрать BIOS PS1", "Select PS1 BIOS"), Filter = "BIOS (*.bin;*.rom)|*.bin;*.rom", CheckFileExists = true };
                if (picker.ShowDialog(dialog) != true) return;
                if (new FileInfo(picker.FileName).Length != 512 * 1024)
                {
                    MessageBox.Show(dialog, T("Размер BIOS должен составлять 512 КБ.", "BIOS must be 512 KB."), T("Неверный BIOS", "Invalid BIOS"), MessageBoxButton.OK, MessageBoxImage.Warning);
                    return;
                }
                library.BiosPath = picker.FileName;
                Save();
                bios.Text = library.BiosPath;
                Status(T("Путь к BIOS сохранён.", "BIOS path saved."));
            });
            clear.Click += (s, e) => Guard(() =>
            {
                library.BiosPath = null;
                Save();
                bios.Text = library.GetBiosPath(AppDomain.CurrentDomain.BaseDirectory) ?? "";
                Status(String.IsNullOrEmpty(bios.Text) ? T("BIOS по умолчанию не найден.", "Default BIOS not found.") : T("Выбран локальный BIOS.", "Local BIOS selected."));
            });
            panel.Children.Add(new TextBlock { Text = T("УПРАВЛЕНИЕ", "CONTROLS"), FontSize = 11, FontWeight = FontWeights.Bold, Foreground = Brush("#75CBE7"), Margin = new Thickness(0, 24, 0, 8) });
            panel.Children.Add(new TextBlock { Text = T("Нажмите кнопку и затем нужную клавишу. Escape отменяет выбор; F8 переключает мышь.", "Click a button, then press a key. Escape cancels; F8 toggles mouse steering."), TextWrapping = TextWrapping.Wrap, Foreground = Brush("#A0AFC0"), Margin = new Thickness(0, 0, 0, 10) });
            int[] keys = library.KeyBindings == null ? InputBindings.Defaults() : (int[])library.KeyBindings.Clone();
            var keyButtons = new List<Button>();
            int waiting = -1;
            Action updateKeys = () =>
            {
                for (int i = 0; i < keyButtons.Count; i++)
                    keyButtons[i].Content = waiting == i ? T("Нажмите клавишу…", "Press a key…") : KeyInterop.KeyFromVirtualKey(keys[i]).ToString();
            };
            string[] directions = { "Вверх", "Вниз", "Влево", "Вправо" };
            for (int i = 0; i < InputBindings.Names.Length; i++)
            {
                int index = i;
                var row = new Grid { Margin = new Thickness(0, 2, 0, 2) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(110) });
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(200) });
                row.Children.Add(new TextBlock { Text = i < directions.Length ? T(directions[i], InputBindings.Names[i]) : InputBindings.Names[i], VerticalAlignment = VerticalAlignment.Center });
                var button = new Button { Name = "Binding" + InputBindings.Names[i], Padding = new Thickness(8, 4, 8, 4), HorizontalContentAlignment = HorizontalAlignment.Left };
                Grid.SetColumn(button, 1);
                row.Children.Add(button);
                keyButtons.Add(button);
                button.Click += (s, e) => { waiting = index; updateKeys(); button.Focus(); };
                button.PreviewKeyDown += (s, e) =>
                {
                    if (waiting != index) return;
                    e.Handled = true;
                    Key key = e.Key == Key.System ? e.SystemKey : e.Key;
                    if (key == Key.Escape) { waiting = -1; updateKeys(); return; }
                    int code = KeyInterop.VirtualKeyFromKey(key);
                    if (code == 0xA0 || code == 0xA1) code = 0x10;
                    if (code == 0xA2 || code == 0xA3) code = 0x11;
                    if (!InputBindings.ValidKey(code) || keys.Where((k, n) => n != index).Contains(code))
                    {
                        MessageBox.Show(dialog, T("Клавиша недоступна или уже назначена. Выберите другую.", "This key is unavailable or already assigned. Choose another."), T("Назначение клавиш", "Key bindings"), MessageBoxButton.OK, MessageBoxImage.Warning);
                        button.Focus();
                        return;
                    }
                    keys[index] = code;
                    waiting = -1;
                    updateKeys();
                };
                panel.Children.Add(row);
            }
            updateKeys();
            var keyActions = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 12, 0, 0) };
            var saveKeys = new Button { Name = "SaveKeysButton", Content = T("СОХРАНИТЬ КЛАВИШИ", "SAVE KEYS"), Padding = new Thickness(12, 8, 12, 8), Margin = new Thickness(0, 0, 8, 0) };
            var resetKeys = new Button { Content = T("СБРОСИТЬ", "RESET"), Padding = new Thickness(12, 8, 12, 8) };
            saveKeys.Click += (s, e) => Guard(() =>
            {
                if (!InputBindings.Valid(keys)) throw new InvalidDataException(T("Неверные назначения клавиш.", "Invalid key bindings."));
                library.KeyBindings = (int[])keys.Clone();
                Save();
                Status(T("Настройки клавиш сохранены для следующего запуска игры.", "Key bindings saved for the next game launch."));
            });
            resetKeys.Click += (s, e) => { keys = InputBindings.Defaults(); waiting = -1; updateKeys(); };
            keyActions.Children.Add(saveKeys);
            keyActions.Children.Add(resetKeys);
            panel.Children.Add(keyActions);
            dialog.Content = new ScrollViewer { Content = panel, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled };
            dialog.ShowDialog();
        }

        private void Status(string text) { Element<TextBlock>("StatusText").Text = text; }

        private void Refresh()
        {
            RefreshHero();
            RefreshGrid();
        }

        private void RefreshHero()
        {
            bool hasGame = selected != null;
            Element<TextBlock>("HeroEyebrow").Text = hasGame ? T("PLAYSTATION  /  В БИБЛИОТЕКЕ", "PLAYSTATION  /  IN LIBRARY") : T("ВАША КОЛЛЕКЦИЯ", "YOUR COLLECTION");
            Element<TextBlock>("HeroTitle").Text = hasGame ? selected.Title : T("Место для ваших игр", "A place for your games");
            Element<TextBlock>("HeroDescription").Text = hasGame
                ? (File.Exists(selected.Path) ? T("Экспериментальный запуск: совместимость и скорость не гарантируются.", "Experimental launch: compatibility and speed are not guaranteed.") : T("Файл игры не найден. Удалите запись и добавьте файл заново.", "Game file not found. Remove it and add the file again."))
                : T("Добавьте образ игры, чтобы начать собирать библиотеку.", "Add a game image to start your library.");
            Element<Button>("FavoriteButton").IsEnabled = hasGame;
            Element<Button>("PlayButton").IsEnabled = hasGame && File.Exists(selected.Path);
            Element<Button>("FavoriteButton").Content = hasGame && selected.Favorite ? T("★  В ИЗБРАННОМ", "★  FAVORITE") : T("☆  В ИЗБРАННОЕ", "☆  FAVORITE");
            Element<Button>("CoverButton").IsEnabled = hasGame;
            Element<Button>("RemoveButton").IsEnabled = hasGame;
            Element<Image>("HeroCover").Source = hasGame ? CoverFor(selected) : null;
        }

        private ImageSource CoverFor(Game game)
        {
            if (String.IsNullOrEmpty(game.Cover)) return null;
            if (!File.Exists(game.Cover))
            {
                Status(T("Не найдена обложка для «" + game.Title + "». Выберите изображение заново.", "Cover not found for \"" + game.Title + "\". Select it again."));
                return null;
            }
            try { return LoadImage(game.Cover); }
            catch (Exception ex)
            {
                if (!(ex is IOException || ex is NotSupportedException || ex is FileFormatException || ex is UnauthorizedAccessException))
                    throw;
                Status(T("Не удалось открыть обложку для «" + game.Title + "»: ", "Could not open cover for \"" + game.Title + "\": ") + ex.Message);
                return null;
            }
        }

        private void RefreshGrid()
        {
            var grid = Element<WrapPanel>("GameGrid");
            grid.Children.Clear();
            string search = Element<TextBox>("SearchBox").Text.Trim();
            var games = library.Games.Where(g =>
                (filter != "favorites" || g.Favorite) &&
                (filter != "missing" || !File.Exists(g.Path)) &&
                (search.Length == 0 || g.Title.IndexOf(search, StringComparison.CurrentCultureIgnoreCase) >= 0))
                .OrderBy(g => g.Title, StringComparer.CurrentCultureIgnoreCase).ToList();
            Element<TextBlock>("SectionTitle").Text = filter == "favorites" ? T("Избранное", "Favorites") : filter == "missing" ? T("Файл не найден", "Missing files") : T("Все игры", "All games");
            Element<TextBlock>("GameCount").Text = games.Count + " / " + library.Games.Count;
            Element<TextBlock>("EmptyMessage").Visibility = games.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            Element<TextBlock>("EmptyMessage").Text = library.Games.Count == 0
                ? T("Здесь появятся добавленные игры.", "Added games will appear here.") : T("По выбранным условиям игр не найдено.", "No games match the current filters.");
            foreach (Game game in games)
                grid.Children.Add(CreateCard(game));
        }

        private Border CreateCard(Game game)
        {
            var card = new Border
            {
                Width = 168, Height = 226, Margin = new Thickness(5, 5, 9, 9),
                CornerRadius = new CornerRadius(8), Background = Brush("#192330"),
                BorderBrush = Brush(game == selected ? "#77BBD2" : "#344151"),
                BorderThickness = new Thickness(game == selected ? 2 : 1),
                Cursor = Cursors.Hand, ClipToBounds = true,
                Style = (Style)window.FindResource("CardSurface")
            };
            var layout = new Grid();
            layout.RowDefinitions.Add(new RowDefinition { Height = new GridLength(156) });
            layout.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            var art = new Grid { Background = Brush("#27394A"), ClipToBounds = true };
            art.Children.Add(new TextBlock
            {
                Text = game.Title.Substring(0, 1).ToUpperInvariant(), FontSize = 72, FontWeight = FontWeights.Bold,
                Foreground = Brush("#668B9A"), Opacity = 0.35, HorizontalAlignment = HorizontalAlignment.Center,
                VerticalAlignment = VerticalAlignment.Center
            });
            ImageSource cover = CoverFor(game);
            if (cover != null) art.Children.Add(new Image { Source = cover, Stretch = Stretch.UniformToFill });
            var tag = new TextBlock
            {
                Text = game.Favorite ? "PS1   ★" : "PS1", FontSize = 10, FontWeight = FontWeights.Bold,
                Foreground = Brush("#FFFFFF"), Margin = new Thickness(10), HorizontalAlignment = HorizontalAlignment.Left,
                VerticalAlignment = VerticalAlignment.Top, Background = Brush("#B51B2735"), Padding = new Thickness(5, 3, 5, 3)
            };
            art.Children.Add(tag);
            layout.Children.Add(art);
            var details = new StackPanel { Margin = new Thickness(10, 8, 10, 4) };
            details.Children.Add(new TextBlock { Text = game.Title, FontSize = 12, FontWeight = FontWeights.SemiBold, TextTrimming = TextTrimming.CharacterEllipsis, MaxHeight = 34, TextWrapping = TextWrapping.Wrap });
            details.Children.Add(new TextBlock { Text = File.Exists(game.Path) ? T("ОБРАЗ ДОБАВЛЕН", "IMAGE ADDED") : T("ФАЙЛ НЕ НАЙДЕН", "FILE MISSING"), FontSize = 9, Foreground = Brush(File.Exists(game.Path) ? "#8B9AAF" : "#E8B96A"), Margin = new Thickness(0, 4, 0, 0) });
            Grid.SetRow(details, 1);
            layout.Children.Add(details);
            card.Child = layout;
            card.MouseLeftButtonUp += (s, e) =>
            {
                selected = game;
                Guard(Refresh);
                var title = Element<TextBlock>("HeroTitle");
                title.BeginAnimation(UIElement.OpacityProperty, new DoubleAnimation(0.35, 1, TimeSpan.FromMilliseconds(220)));
            };
            return card;
        }
    }

    internal static class Program
    {
        [STAThread]
        private static int Main()
        {
            try
            {
                new Launcher().Run();
                return 0;
            }
            catch (Exception ex)
            {
                MessageBox.Show("Не удалось запустить NOVA:\n" + ex.Message, "NOVA", MessageBoxButton.OK, MessageBoxImage.Error);
                return 1;
            }
        }
    }
}
