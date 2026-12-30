using System;
using Microsoft.VisualBasic;

internal static class StockInputBox
{
    [STAThread]
    static int Main()
    {
        return Interaction.InputBox("Sample text", "Input", "") == "" ? 0 : 1;
    }
}
