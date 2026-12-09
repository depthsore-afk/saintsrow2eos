using System;

internal static class InviteCode
{
    internal static string Problem(string value, string own)
    {
        if (value.Length != 32 || !Array.TrueForAll(value.ToCharArray(), Uri.IsHexDigit))
            return "Код состоит из 32 символов: цифры и буквы A–F.";
        return string.Equals(value, own, StringComparison.OrdinalIgnoreCase)
            ? "Это ваш код. Вставьте код друга." : null;
    }
}
