using System;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace NovaLauncher
{
    internal static class LauncherTests
    {
        private static T FindElement<T>(DependencyObject parent, string name) where T : FrameworkElement
        {
            var element = parent as T;
            if (element != null && element.Name == name) return element;
            foreach (object child in LogicalTreeHelper.GetChildren(parent))
            {
                var dependency = child as DependencyObject;
                if (dependency == null) continue;
                var found = FindElement<T>(dependency, name);
                if (found != null) return found;
            }
            return null;
        }

        [STAThread]
        private static int Main()
        {
            string directory = Path.Combine(Path.GetTempPath(), "nova-launcher-test-" + Guid.NewGuid().ToString("N"));
            string path = Path.Combine(directory, "library.json");
            try
            {
                var store = new LibraryStore(path);
                var library = store.Load();
                string bundledBiosDir = Path.Combine(directory, "NovaPS1", "Launcher", "bios");
                Directory.CreateDirectory(bundledBiosDir);
                string bundledBios = Path.Combine(bundledBiosDir, "SCPH1001.BIN");
                File.WriteAllBytes(bundledBios, new byte[1]);
                if (library.GetBiosPath(directory) != bundledBios)
                    throw new Exception("Bundled BIOS discovery failed");
                library.BiosPath = Path.Combine(directory, "custom.bin");
                if (library.GetBiosPath(directory) != library.BiosPath)
                    throw new Exception("Selected BIOS must take precedence");
                File.Delete(bundledBios);
                Directory.Delete(bundledBiosDir);
                Directory.Delete(Path.Combine(directory, "NovaPS1", "Launcher"));
                string game = Path.Combine(directory, "game.cue");
                if (!library.Add(game) || library.Add(game.ToUpperInvariant()))
                    throw new Exception("Duplicate detection failed");
                library.Games[0].Favorite = true;
                library.Games[0].Cover = Path.Combine(directory, "cover.png");
                library.BiosPath = Path.Combine(directory, "bios.bin");
                store.Save(library);
                var loaded = store.Load();
                if (loaded.Games.Count != 1 || !loaded.Games[0].Favorite ||
                    loaded.Games[0].Path != game || loaded.Games[0].Cover != library.Games[0].Cover ||
                    loaded.BiosPath != library.BiosPath)
                    throw new Exception("Library round trip failed");
                if (loaded.Language != null || loaded.KeyBindings != null)
                    throw new Exception("Old libraries must use default settings");
                string scanDir = Path.Combine(directory, "scan");
                string nested = Path.Combine(scanDir, "nested");
                Directory.CreateDirectory(nested);
                string scanCue = Path.Combine(scanDir, "disc.cue");
                string track = Path.Combine(nested, "track.bin");
                string standalone = Path.Combine(nested, "standalone.bin");
                string psExe = Path.Combine(nested, "program.exe");
                string windowsExe = Path.Combine(nested, "other.exe");
                string scanIso = Path.Combine(nested, "disc.iso");
                File.WriteAllText(scanCue, "FILE \"nested\\track.bin\" BINARY\n");
                File.WriteAllBytes(track, new byte[1]);
                File.WriteAllBytes(standalone, new byte[1]);
                File.WriteAllText(psExe, "PS-X EXE");
                File.WriteAllText(windowsExe, "MZ");
                File.WriteAllBytes(scanIso, new byte[1]);
                var scanned = FolderImporter.FindGames(scanDir);
                if (scanned.Count != 3 || !scanned.Contains(scanCue) || !scanned.Contains(standalone) || !scanned.Contains(psExe))
                    throw new Exception("Recursive import or CUE track filtering failed");
                File.Delete(scanCue);
                File.Delete(track);
                File.Delete(standalone);
                File.Delete(psExe);
                File.Delete(windowsExe);
                File.Delete(scanIso);
                Directory.Delete(nested);
                Directory.Delete(scanDir);
                var launcher = new Launcher(path);
                Window window = launcher.Window;
                window.Show();
                ((Button)window.FindName("LanguageButton")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if (store.Load().Language != "en" || ((TextBlock)window.FindName("LibraryLabel")).Text != "Library")
                    throw new Exception("Language switch or persistence failed");
                Exception settingsError = null;
                window.Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() =>
                {
                    Window settings = window.OwnedWindows.Cast<Window>().First();
                    try
                    {
                        var binding = FindElement<Button>(settings, "BindingCross");
                        var save = FindElement<Button>(settings, "SaveKeysButton");
                        if (binding == null || save == null) throw new Exception("Settings controls not found");
                        binding.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                        binding.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(settings), 0, Key.Z)
                        {
                            RoutedEvent = Keyboard.PreviewKeyDownEvent
                        });
                        save.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                    }
                    catch (Exception ex) { settingsError = ex; }
                    finally { settings.Close(); }
                }));
                ((Button)window.FindName("BiosButton")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if (settingsError != null) throw new Exception("Key settings interaction failed", settingsError);
                if (store.Load().KeyBindings == null || store.Load().KeyBindings[4] != 0x5A)
                    throw new Exception("Key setting was not saved through the UI");
                var grid = (WrapPanel)window.FindName("GameGrid");
                if (grid.Children.Count != 1) throw new Exception("Game card not rendered");
                var card = (Border)grid.Children[0];
                card.RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice, 0) { RoutedEvent = Mouse.MouseEnterEvent });
                var search = (TextBox)window.FindName("SearchBox");
                search.Text = "not-a-game";
                if (grid.Children.Count != 0) throw new Exception("Search filter failed");
                search.Text = "";
                ((Button)window.FindName("FavoriteButton")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if (store.Load().Games[0].Favorite) throw new Exception("Favorite change not saved");
                ((Button)window.FindName("FavoritesButton")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if (grid.Children.Count != 0) throw new Exception("Favorites filter failed");
                ((Button)window.FindName("MissingButton")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if (grid.Children.Count != 1) throw new Exception("Missing-file filter failed");
                if (((Button)window.FindName("PlayButton")).IsEnabled) throw new Exception("Missing game must not be enabled");
                window.Close();
                string launcherDir = directory;
                string buildDir = Path.Combine(directory, "NovaPS1", "build", "bin");
                Directory.CreateDirectory(buildDir);
                string core = Path.Combine(buildDir, "nova-ps1.exe");
                string bios = Path.Combine(directory, "bios.bin");
                File.WriteAllBytes(core, new byte[1]);
                File.WriteAllBytes(bios, new byte[512 * 1024]);
                File.WriteAllBytes(game, new byte[1]);
                var availableLauncher = new Launcher(path);
                availableLauncher.Window.Show();
                if (!((Button)availableLauncher.Window.FindName("PlayButton")).IsEnabled)
                    throw new Exception("Existing game must be launchable");
                availableLauncher.Window.Close();
                var start = Launcher.CreateGameStartInfo(launcherDir, bios, game);
                if (start.FileName != core || !start.Arguments.Contains("\"" + game + "\"") ||
                    !start.Arguments.Contains("\"" + bios + "\""))
                    throw new Exception("Experimental launch arguments failed");
                var keys = InputBindings.Defaults();
                keys[4] = 0x5A;
                loaded = store.Load();
                loaded.KeyBindings = keys;
                store.Save(loaded);
                if (store.Load().KeyBindings[4] != 0x5A ||
                    !Launcher.CreateGameStartInfo(launcherDir, bios, game, keys).Arguments.Contains("--keys 38,40,37,39,90,"))
                    throw new Exception("Custom key persistence or launch arguments failed");
                keys[4] = keys[5];
                if (InputBindings.Valid(keys)) throw new Exception("Duplicate keys accepted");
                string iso = Path.Combine(directory, "game.iso");
                File.WriteAllBytes(iso, new byte[1]);
                bool rejectedIso = false;
                try { Launcher.CreateGameStartInfo(launcherDir, bios, iso); }
                catch (NotSupportedException) { rejectedIso = true; }
                if (!rejectedIso) throw new Exception("Unsupported ISO must be rejected");
                File.Delete(iso);
                File.Delete(game);
                File.Delete(bios);
                File.Delete(core);
                Directory.Delete(buildDir);
                Directory.Delete(Path.Combine(directory, "NovaPS1", "build"));
                Directory.Delete(Path.Combine(directory, "NovaPS1"));
                loaded = store.Load();
                loaded.Games.Clear();
                store.Save(loaded);
                if (store.Load().Games.Count != 0)
                    throw new Exception("Library replacement failed");
                Console.WriteLine("Launcher library tests passed.");
                return 0;
            }
            finally
            {
                if (File.Exists(path)) File.Delete(path);
                if (Directory.Exists(directory)) Directory.Delete(directory);
            }
        }
    }
}
