// Run Seek from the command line:
//   dart run tool/seek_cli.dart <rootword> [--meaning <folder>] "question" ...
import 'package:root_word/pack.dart';
import 'package:root_word/seek.dart';

Future<void> main(List<String> args) async {
  final p = await Pack.open(args[0]);
  var rest = args.skip(1).toList();
  String? meaning;
  if (rest.isNotEmpty && rest.first == '--meaning') {
    meaning = rest[1];
    rest = rest.skip(2).toList();
  }
  final s = await Seek.load(p, meaningDir: meaning ?? '/nonexistent');
  for (final q in rest) {
    final r = s.search(q);
    print(q);
    print('   ${r.take(10).map((x) => '${p.books[x.book].name} ${x.chapter}:${x.first}${x.last > x.first ? '-${x.last}' : ''}').join(', ')}');
  }
}
