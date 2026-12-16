using System;
using System.IO;
using System.Windows.Forms;

internal static class Install
{
    const string Title = "Saints Row 2 · Поиск игр по LAN";

    static string Locate()
    {
        string here = AppDomain.CurrentDomain.BaseDirectory;
        if (File.Exists(Path.Combine(here, "SR2_pc.exe"))) return here;
        foreach (var drive in DriveInfo.GetDrives())
        {
            if (drive.DriveType != DriveType.Fixed || !drive.IsReady) continue;
            foreach (var relative in new[] {
                @"GOG Games\Saints Row 2", @"Games\Saints Row 2",
                @"Program Files\GOG Galaxy\Games\Saints Row 2",
                @"Program Files (x86)\GOG Galaxy\Games\Saints Row 2",
                @"SteamLibrary\steamapps\common\Saints Row 2",
                @"Program Files (x86)\Steam\steamapps\common\Saints Row 2" })
            {
                string folder = Path.Combine(drive.RootDirectory.FullName, relative);
                if (File.Exists(Path.Combine(folder, "SR2_pc.exe"))) return folder;
            }
        }
        return here;
    }

    [STAThread]
    static void Main()
    {
        Application.EnableVisualStyles();
        try
        {
            using (var picker = new OpenFileDialog {
                Title = "Выберите SR2_pc.exe из папки игры GOG или Steam",
                InitialDirectory = Locate(), Filter = "Saints Row 2|SR2_pc.exe",
                CheckFileExists = true, RestoreDirectory = true })
            {
                if (picker.ShowDialog() != DialogResult.OK) return;
                if (!String.Equals(Path.GetFileName(picker.FileName), "SR2_pc.exe",
                                   StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Выберите именно SR2_pc.exe.");
                string folder = Path.GetDirectoryName(picker.FileName);
                string mod = Path.Combine("scripts", "SR2-EOS-LAN.asi");
                string source = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, mod);
                string destination = Path.Combine(folder, mod);
                if (!File.Exists(source)) throw new IOException("Распакуйте архив целиком.");
                if (String.Equals(source, destination, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Файл мода уже в папке игры.");
                string prompt = "Закройте игру. Установить мод в папку?\n" + folder;
                if (!File.Exists(Path.Combine(folder, "juiced.ini")) ||
                    !File.Exists(Path.Combine(folder, "loose.txt")))
                    prompt += "\n\nНе найдены все файлы Juiced Patch. Проверьте установку патча.";
                if (MessageBox.Show(prompt, Title, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
                Directory.CreateDirectory(Path.GetDirectoryName(destination));
                string temp = destination + "." + Guid.NewGuid().ToString("N") + ".tmp";
                string backup = null;
                try
                {
                    File.Copy(source, temp);
                    if (File.Exists(destination))
                    {
                        backup = destination + "." + Guid.NewGuid().ToString("N") + ".bak";
                        File.Replace(temp, destination, backup);
                    }
                    else File.Move(temp, destination);
                }
                finally { if (File.Exists(temp)) File.Delete(temp); }
                MessageBox.Show("Мод установлен. Проверьте наличие ASI-загрузчика.\n" +
                    "В Mod Manager выберите File → Change Game Folder и укажите папку:\n" +
                    folder + (backup == null ? "" : "\n\nРезервная копия:\n" + backup), Title);
            }
        }
        catch (Exception error)
        {
            MessageBox.Show(error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }
}
