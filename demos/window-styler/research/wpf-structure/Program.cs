// Read layout metadata only. Never instantiate application types, XAML or markup extensions.
using System.Reflection.PortableExecutable;
using System.Reflection.Metadata;
using System.Resources;
using System.Xml.Linq;
using ICSharpCode.BamlDecompiler;
if (args.Length < 2 || !Path.IsPathFullyQualified(args[0]) || args[0].StartsWith(@"\\"))
    throw new ArgumentException("Specify a local assembly and its compiled page names.");
var path = Path.GetFullPath(args[0]);
using var fs = File.OpenRead(path);
using var pe = new PEReader(fs);
var meta = pe.GetMetadataReader();
var resources = pe.PEHeaders.CorHeader.ResourcesDirectory.RelativeVirtualAddress;
var allPages = args.Length == 2 && args[1] == "--all-pages";
var shapes = new List<object>();
var attributes = new HashSet<string> { "Row", "RowSpan", "Column", "ColumnSpan", "Grid.Row", "Grid.RowSpan", "Grid.Column", "Grid.ColumnSpan",
    "UseSnapLayout", "ExtendsContentIntoTitleBar", "ShowHelp", "ShowMaximize", "ShowMinimize", "Panel.ZIndex",
    "WindowChrome.IsHitTestVisibleInChrome", "UseAeroCaptionButtons", "CaptionHeight",
    "Width", "Height", "Orientation", "HorizontalAlignment", "VerticalAlignment",
    "ButtonType", "TitleBarButton.ButtonType", "Command", "CommandTarget", "CommandParameter", "DockPanel.Dock", "Padding", "DataContext", "Visibility", "WindowStyle", "Property",
    "Name", "AllowsTransparency", "CornerRadius", "Margin", "SizeToContent",
    "Style", "Click", "IsChecked", "ResizeMode", "IsHitTestVisible", "IsEnabled",
    "GlyphButton.Name", "FrameworkElement.Width", "FrameworkElement.Height", "FrameworkElement.HorizontalAlignment",
    "FrameworkElement.VerticalAlignment", "AutomationProperties.AutomationId", "AutomationProperties.Name", "ToolTip", "ContentTemplate",
    "MouseLeftButtonDown", "MouseDown", "LastChildFill", "IsCancel", "IsDefault",
    "WindowChrome", "WindowChrome.WindowChrome", "Key", "TargetType", "Value" };
var xaml = new XamlDecompiler(path, new BamlDecompilerSettings { ThrowOnAssemblyResolveErrors = false });
foreach (var h in meta.ManifestResources) {
    var res = meta.GetManifestResource(h);
    if (!res.Implementation.IsNil || !System.Text.RegularExpressions.Regex.IsMatch(meta.GetString(res.Name), @"\.g(?:\.[a-zA-Z]{2,8}(?:-[a-zA-Z0-9]{1,8})*)?\.resources$",
        System.Text.RegularExpressions.RegexOptions.IgnoreCase | System.Text.RegularExpressions.RegexOptions.CultureInvariant)) continue;
    var block = pe.GetSectionData(checked(resources + (int)res.Offset)).GetReader();
    using var table = new MemoryStream(block.ReadBytes(block.ReadInt32()), false);
    using var pages = new ResourceReader(table);
    var en = pages.GetEnumerator();
    while (en.MoveNext()) {
        var key = (string)en.Key;
        if (allPages ? !key.EndsWith(".baml", StringComparison.OrdinalIgnoreCase) : !args.Skip(1).Contains(key))
            continue;
        pages.GetResourceData(key, out string kind, out byte[] data);
        if (kind != "ResourceTypeCode.Stream") throw new InvalidDataException();
        using var input = new MemoryStream(data, 4, data.Length-4, false);
        var result = xaml.Decompile(input);
        var selected = result.Xaml.Descendants().Where(el => el == result.Xaml.Root || el.Ancestors().Count() <= 2 ||
            // Design surfaces can draw caption glyphs in a DockPanel.
            // Record the element types even when they are not Buttons.
            // A notification can share row zero with the title or span it.
            // Keep the other children so row ownership is visible in the report.
            el.Parent?.Name.LocalName is "Grid" or "DockPanel" or "GlyphButton" ||
            el.Ancestors().Any(parent => parent.Name.LocalName is "TitleBar" or "WindowButtons" or "DragUndockHeader") ||
            el.Name.LocalName is "CaptionBorder" or "ContentPresenter" or "ContentControl" or "WindowButtons" or "WindowViewModelPresenter" or "WindowTitleBar" or "WindowTitleBarButton" ||
            el.Name.LocalName.EndsWith("Button", StringComparison.Ordinal) ||
            el.Name.LocalName is "TitleBar" or "Grid" or "RowDefinition" or "ColumnDefinition"
             or "ToggleButton" or "Style" or "DockPanel" or "Border" or "Image" or "ControlTemplate" or "WindowChrome" or "TextBlock" or "StackPanel" or "CustomButton" or "Button" or "Setter")
            .Select(el => new {
                depth = el.Ancestors().Count(),
                type = el.Name.LocalName,
                field = el.Attributes().FirstOrDefault(a => a.Name.LocalName == "Name" && a.Name.NamespaceName.EndsWith("/xaml"))?.Value,
                children = el.Name.LocalName is "Grid" or "DockPanel"
                    ? el.Elements().Select(child => child.Name.LocalName).ToArray() : null,
                properties = el.Attributes().Where(a => !a.IsNamespaceDeclaration && (attributes.Contains(a.Name.LocalName) ||
                    (el.Name.LocalName == "GlyphButton" && a.Name.LocalName.Split('.')[^1] is
                        "Command" or "CommandTarget" or "Click" or "Style" or "Margin" or "Padding" or "IsCancel" or "Visibility" or "IsHitTestVisibleInChrome")))
                    .ToDictionary(a => a.Name.LocalName, a => a.Value),
                titleBindings = el.Attributes().Where(a => a.Name.LocalName is "Text" or "Content" or "AutomationProperties.Name"
                        && a.Value.StartsWith("{Binding") && a.Value.Contains("Title"))
                    .Select(a => a.Value).ToArray(),
                clickHandler = el.Attribute("Click") != null,
                mouseLeftButtonDown = el.Attribute("MouseLeftButtonDown") != null,
                image = el.Name.LocalName == "Image" ? Path.GetFileName(el.Attribute("Source")?.Value) : null
            }).ToArray();
        shapes.Add(new {
            key, sha256 = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(data)),
            layout = selected
        });
    }
}
if (!allPages && shapes.Count != args.Skip(1).Distinct().Count()) throw new InvalidDataException("Missing layout");
object output = allPages
    ? new { roles = WindowChanger.Inventory.WpfWindowRoles.Inspect(pe), pages = shapes }
    : shapes;
Console.WriteLine(System.Text.Json.JsonSerializer.Serialize(output,
    new System.Text.Json.JsonSerializerOptions { WriteIndented = true }));
