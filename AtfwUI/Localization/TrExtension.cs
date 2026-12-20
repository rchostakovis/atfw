using System.Windows.Data;
using System.Windows.Markup;

namespace AtfwUI.Localization;

/// <summary>
/// <c>{l:Tr Chave}</c>: texto traduzido, ligado a <see cref="Loc.Instance"/> para mudar junto com
/// o idioma. Funciona também em cabeçalhos de coluna do DataGrid (a ligação tem Source explícita).
/// </summary>
[MarkupExtensionReturnType(typeof(object))]
public sealed class TrExtension(string key) : MarkupExtension
{
    [ConstructorArgument("key")]
    public string Key { get; set; } = key;

    public override object ProvideValue(IServiceProvider serviceProvider) =>
        new Binding($"[{Key}]") { Source = Loc.Instance, Mode = BindingMode.OneWay }
            .ProvideValue(serviceProvider);
}
