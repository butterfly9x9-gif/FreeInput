using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace Mapper.Frontend;

// Host-owned consent remains outside page/profile data; also works without WebView2.
internal sealed class ProductDialog : Window
{
    internal readonly TextBlock Description;
    internal readonly Button Primary;
    internal readonly Button Secondary;
    internal readonly StackPanel Actions;

    internal ProductDialog(string title, string description, string theme, string accept, string cancel)
    {
        var light = theme == "light";
        var mono = theme == "mono";
        Brush Color(string hex) => new SolidColorBrush((System.Windows.Media.Color)ColorConverter.ConvertFromString(hex));
        var background = Color(light ? "#FFFFFF" : mono ? "#000000" : "#181B18");
        var foreground = Color(light ? "#161916" : "#F7F8FB");
        var border = Color(light ? "#CAD0CA" : mono ? "#777777" : "#3B423B");
        var accent = Color(mono ? "#FFFFFF" : light ? "#008653" : "#00E676");
        Title = title; Width = 540; MaxWidth = Math.Max(320, SystemParameters.WorkArea.Width - 32);
        SizeToContent = SizeToContent.Height; MaxHeight = SystemParameters.WorkArea.Height - 32;
        ResizeMode = ResizeMode.NoResize; WindowStyle = WindowStyle.None;
        WindowStartupLocation = WindowStartupLocation.CenterOwner; ShowInTaskbar = false;
        Background = background; Foreground = foreground;
        FontFamily = new FontFamily("Segoe UI, Microsoft YaHei UI"); FontSize = 15;
        var content = new StackPanel { Margin = new Thickness(28) };
        var heading = new TextBlock { Text = title, FontSize = 23, FontWeight = FontWeights.SemiBold, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 18) };
        heading.MouseLeftButtonDown += (_, e) => { if (e.ButtonState == MouseButtonState.Pressed) DragMove(); };
        content.Children.Add(heading);
        Description = new TextBlock { Text = description, TextWrapping = TextWrapping.Wrap, LineHeight = 25, Foreground = Color(light ? "#4B554B" : mono ? "#D0D0D0" : "#BEC7BE") };
        content.Children.Add(Description);
        Actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 26, 0, 0) };
        Button Make(string text, bool primary)
        {
            var button = new Button { Content = text, Padding = new Thickness(18, 11, 18, 11), Margin = new Thickness(8, 0, 0, 0), MinWidth = 88,
                Background = primary ? accent : background, Foreground = primary ? Color(light ? "#FFFFFF" : mono ? "#000000" : "#001A0C") : foreground,
                BorderBrush = primary ? accent : border, BorderThickness = new Thickness(1), Cursor = Cursors.Hand };
            var template = new ControlTemplate(typeof(Button));
            var frame = new FrameworkElementFactory(typeof(Border));
            frame.SetValue(Border.CornerRadiusProperty, new CornerRadius(8));
            frame.SetValue(Border.BackgroundProperty, new TemplateBindingExtension(Control.BackgroundProperty));
            frame.SetValue(Border.BorderBrushProperty, new TemplateBindingExtension(Control.BorderBrushProperty));
            frame.SetValue(Border.BorderThicknessProperty, new TemplateBindingExtension(Control.BorderThicknessProperty));
            frame.SetValue(Border.PaddingProperty, new TemplateBindingExtension(Control.PaddingProperty));
            var presenter = new FrameworkElementFactory(typeof(ContentPresenter));
            presenter.SetValue(ContentPresenter.HorizontalAlignmentProperty, HorizontalAlignment.Center);
            presenter.SetValue(ContentPresenter.VerticalAlignmentProperty, VerticalAlignment.Center);
            frame.AppendChild(presenter); template.VisualTree = frame;
            var hover = new Trigger { Property = IsMouseOverProperty, Value = true };
            hover.Setters.Add(new Setter(OpacityProperty, 0.82)); template.Triggers.Add(hover);
            button.Template = template;
            return button;
        }
        Secondary = Make(cancel, false); Primary = Make(accept, true);
        Actions.Children.Add(Secondary); Actions.Children.Add(Primary); content.Children.Add(Actions);
        Content = new Border { BorderBrush = border, BorderThickness = new Thickness(1), Child = new ScrollViewer { Content = content, VerticalScrollBarVisibility = ScrollBarVisibility.Auto } };
        Secondary.Click += (_, _) => DialogResult = false;
        PreviewKeyDown += (_, e) => { if (e.Key == Key.Escape) { DialogResult = false; e.Handled = true; } };
        Loaded += (_, _) => Secondary.Focus(); // Enter must not accidentally authorize output.
    }

    internal static bool Confirm(Window owner, string title, string description, string theme, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var dialog = new ProductDialog(title, description, theme, UiLanguage.Choose("启动映射","Start mapping"), UiLanguage.Choose("取消","Cancel")) { Owner = owner };
        dialog.Primary.Click += (_, _) => { if (!token.IsCancellationRequested) dialog.DialogResult = true; };
        using var registration = token.Register(() => dialog.Dispatcher.BeginInvoke(new Action(() => { if (dialog.IsVisible) dialog.DialogResult = false; })));
        var accepted = dialog.ShowDialog() == true;
        token.ThrowIfCancellationRequested();
        return accepted;
    }
}
