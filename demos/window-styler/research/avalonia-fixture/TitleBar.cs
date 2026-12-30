namespace OwnedAvaloniaFixture;

// Models the published title host contract using fixture-owned controls.
public sealed class TitleBar : Avalonia.Controls.UserControl
{
    public Action? ObserveNextRender { get; set; }

    public override void Render(Avalonia.Media.DrawingContext context)
    {
        base.Render(context);
        var observer = ObserveNextRender;
        ObserveNextRender = null;
        observer?.Invoke();
    }
}
