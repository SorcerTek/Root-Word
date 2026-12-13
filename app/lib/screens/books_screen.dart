// Root Word - the Books page: the 66 books, then the chapters of one.
import 'package:flutter/material.dart';

import '../main.dart';
import '../theme.dart';

class BooksScreen extends StatelessWidget {
  const BooksScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final p = a.pack!;
    final c = RwColors.of(a.settings.night);
    Widget section(String title, bool nt) => Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Padding(
              padding: const EdgeInsets.fromLTRB(4, 18, 4, 10),
              child: Text(title, style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold, color: c.heading)),
            ),
            Wrap(
              spacing: 8,
              runSpacing: 8,
              children: [
                for (final b in p.books.where((b) => b.nt == nt))
                  SizedBox(
                    width: 168,
                    child: OutlinedButton(
                      style: OutlinedButton.styleFrom(
                        padding: const EdgeInsets.symmetric(vertical: 14),
                        backgroundColor: b.index == a.book ? c.bar : c.button,
                        side: BorderSide(color: c.line),
                      ),
                      onPressed: () {
                        if (b.chapters == 1) {
                          a.openChapter(b.index, 1);
                          Navigator.pop(context);
                        } else {
                          Navigator.push(context, MaterialPageRoute(builder: (_) => ChaptersScreen(book: b.index)));
                        }
                      },
                      child: Text(b.name, style: TextStyle(fontSize: 16, color: c.buttonText)),
                    ),
                  ),
              ],
            ),
          ],
        );
    return Scaffold(
      appBar: AppBar(title: const Text('Books')),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 1000),
          child: ListView(
            padding: const EdgeInsets.all(20),
            children: [section('Old Testament', false), section('New Testament', true)],
          ),
        ),
      ),
    );
  }
}

class ChaptersScreen extends StatelessWidget {
  final int book;
  const ChaptersScreen({super.key, required this.book});

  @override
  Widget build(BuildContext context) {
    final a = AppScope.of(context);
    final b = a.pack!.books[book];
    final c = RwColors.of(a.settings.night);
    return Scaffold(
      appBar: AppBar(title: Text(b.name)),
      body: Center(
        child: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 900),
          child: GridView.extent(
            padding: const EdgeInsets.all(20),
            maxCrossAxisExtent: 84,
            mainAxisSpacing: 8,
            crossAxisSpacing: 8,
            children: [
              for (var ch = 1; ch <= b.chapters; ch++)
                OutlinedButton(
                  style: OutlinedButton.styleFrom(
                    backgroundColor: book == a.book && ch == a.chapter ? c.bar : c.button,
                    side: BorderSide(color: c.line),
                    padding: EdgeInsets.zero,
                  ),
                  onPressed: () {
                    a.openChapter(book, ch);
                    Navigator.of(context).popUntil((r) => r.isFirst);
                  },
                  child: Text('$ch', style: TextStyle(fontSize: 18, color: c.buttonText)),
                ),
            ],
          ),
        ),
      ),
    );
  }
}
